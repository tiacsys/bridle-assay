/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdlib.h>

#include <zephyr/kernel.h>
#include <zephyr/zbus/zbus.h>
#include <zephyr/ztest.h>

#include <bridle/telemetry/telemetry.h>

#include <bridle_assay/heater.h>
#include <bridle_assay/heater_plant.h>

#include "reader.h"

#define PERIOD CONFIG_BRIDLE_ASSAY_HEATER_PERIOD_MS
#define ROOM   20000

static bool block_listener;
static K_SEM_DEFINE(unblock, 0, 1);

/* A listener that blocks stops the messages on the zbus channel. */
static void on_state(const struct zbus_channel *chan)
{
	ARG_UNUSED(chan);

	if (block_listener) {
		(void)k_sem_take(&unblock, K_FOREVER);
	}
}

ZBUS_LISTENER_DEFINE(test_listener, on_state);
ZBUS_CHAN_ADD_OBS(heater_chan, test_listener, 1);

/* The first sample with this value of the element at or after a time, or NULL */
static const struct sample *find_element(int32_t element, uint64_t after)
{
	for (size_t i = 0; i < temperatures.count; i++) {
		if (temperatures.list[i].at >= after && temperatures.list[i].element == element) {
			return &temperatures.list[i];
		}
	}

	return NULL;
}

static void before(void *fixture)
{
	ARG_UNUSED(fixture);

	heater_off();
	heater_plant_fail_sensor(false);
	heater_plant_set_temperature(ROOM);
	k_msleep(3 * PERIOD);
	reader_open();
}

static void after(void *fixture)
{
	ARG_UNUSED(fixture);

	reader_close();
	block_listener = false;
	k_sem_give(&unblock);
	heater_off();
	k_msleep(PERIOD);
	k_sem_reset(&unblock);
}

ZTEST_SUITE(heater_telemetry, NULL, NULL, before, after, NULL);

/* The temperature does not change, thus the zbus channel has no messages. */
ZTEST(heater_telemetry, test_a_sample_for_each_measurement)
{
	reader_run(5000);
	zassert_between_inclusive(temperatures.count, 5000 / PERIOD - 6, 5000 / PERIOD);
	for (size_t i = 0; i < temperatures.count; i++) {
		zassert_equal(temperatures.list[i].value, ROOM);
		zassert_equal(temperatures.list[i].element, 0);
		if (i > 0) {
			zassert_between_inclusive(temperatures.list[i].at -
							  temperatures.list[i - 1].at,
						  PERIOD * MS, (PERIOD + 2) * MS);
		}
	}
}

/* Also if nobody can publish on the zbus channel */
ZTEST(heater_telemetry, test_states_have_the_time_of_the_change)
{
	const struct change *change;
	uint64_t start;

	block_listener = true;
	reader_run(250);
	start = telemetry_now();
	zassert_ok(heater_set(37000));
	reader_run(10000);

	change = find_change("heater", "target", "37000 m", start);
	zassert_not_null(change);
	zassert_true(change->at - start <= MS);
	change = find_change("heater", "state", "heating", start);
	zassert_not_null(change);
	zassert_true(change->at - start <= MS);
	zassert_not_null(find_element(1, start));
	zassert_true(find_element(1, start)->at - start <= 2 * MS);

	/* The state fits to the sample with the same time. */
	change = find_change("heater", "state", "holding", start);
	zassert_not_null(change);
	for (size_t i = 0; i < temperatures.count; i++) {
		bool reached = abs(temperatures.list[i].value - 37000) <= 500;

		if (temperatures.list[i].at + 2 * MS < change->at) {
			zassert_false(reached, "%d", temperatures.list[i].value);
		} else if (temperatures.list[i].at <= change->at) {
			zassert_true(reached, "%d", temperatures.list[i].value);
		}
	}

	start = telemetry_now();
	zassert_ok(heater_off());
	reader_run(300);
	zassert_not_null(find_element(0, start));
	zassert_true(find_element(0, start)->at - start <= 2 * MS);
	zassert_is_null(find_element(1, find_element(0, start)->at));
	change = find_change("heater", "state", "off", start);
	zassert_not_null(change);
	zassert_true(change->at - start <= MS);
	zassert_not_null(find_change("heater", "target", "null", start));
}

ZTEST(heater_telemetry, test_sensor_failure)
{
	int last = 0;
	const struct change *change;
	uint64_t start;
	uint64_t end;

	zassert_ok(heater_set(60000));
	reader_run(1000);
	start = telemetry_now();
	heater_plant_fail_sensor(true);
	reader_run(1000);
	end = telemetry_now();
	heater_plant_fail_sensor(false);
	reader_run(1000);

	change = find_change("heater", "fault", "sensor failure", start);
	zassert_not_null(change);
	zassert_true(change->at - start <= (PERIOD + 2) * MS);
	zassert_not_null(find_change("heater", "state", "off", start));
	zassert_not_null(find_change("heater", "fault", "none", end));
	/* The last sample shows that the element is off. Then the curve has a gap. */
	for (size_t i = 0; i < temperatures.count; i++) {
		if (temperatures.list[i].at > start && temperatures.list[i].at < end) {
			zassert_equal(temperatures.list[i].at, change->at);
			zassert_equal(temperatures.list[i].element, 0);
			zassert_true(i > 0 && temperatures.list[i - 1].element == 1);
			zassert_equal(temperatures.list[i].value, temperatures.list[i - 1].value);
			last++;
		}
	}
	zassert_equal(last, 1, "%d samples during the failure", last);
	zassert_true(temperatures.list[temperatures.count - 1].at > end);
}

/* heater_off() switches the element off itself, before the control thread can measure. */
ZTEST(heater_telemetry, test_off_before_the_next_measurement)
{
	const int own = k_thread_priority_get(k_current_get());
	uint64_t start;
	uint64_t end;

	zassert_ok(heater_set(60000));
	reader_run(1000);
	/* The control thread does not run, as if it hangs in the sensor driver. */
	k_thread_priority_set(k_current_get(), K_HIGHEST_THREAD_PRIO);
	start = telemetry_now();
	zassert_ok(heater_off());
	k_busy_wait(5000);
	end = telemetry_now();
	k_thread_priority_set(k_current_get(), own);
	reader_run(300);

	zassert_not_null(find_element(0, start));
	zassert_true(find_element(0, start)->at < end);
	zassert_is_null(find_element(1, start));
}

/* The control works as before, and the loss is known. */
ZTEST(heater_telemetry, test_reader_that_hangs)
{
	struct heater_state state;

	zassert_ok(heater_set(37000));
	k_msleep(30000);
	for (int i = 0; i < 100; i++) {
		heater_get(&state);
		zassert_true(state.on && state.reached, "temperature %d", state.temperature_mc);
		zassert_within(heater_plant_get_temperature(), 37000, 600);
		k_msleep(PERIOD);
	}
	reader_run(1000);
	zassert_true(lost > 0);
	zassert_between_inclusive(temperatures.count + lost, 41000 / PERIOD - 20,
				  41000 / PERIOD + 100);
}
