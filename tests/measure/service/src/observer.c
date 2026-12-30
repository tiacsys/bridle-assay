/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/* What the observer of the service gets: each sample and each change. */

#include <stdlib.h>

#include <zephyr/kernel.h>
#include <zephyr/ztest.h>

#include <bridle_assay/measure.h>
#include <bridle_assay/signals.h>

#include "measure_observer.h"

#define PERIOD_MS CONFIG_BRIDLE_ASSAY_MEASURE_PERIOD_MS
#define FLUID_ON  DT_PROP(DT_INST(0, tiac_assay_measure), fluid_on_millivolt)

/* The time is exact to 1 ms. */
#define PRECISION USEC_PER_MSEC

static struct {
	uint64_t time_us;
	int16_t fluid_mv;
} samples[200];
static size_t sample_count;

static struct {
	uint64_t time_us;
	struct measure_state state;
} changes[8];
static size_t change_count;

void measure_observe_sample(uint64_t time_us, const int16_t *values)
{
	if (sample_count < ARRAY_SIZE(samples)) {
		samples[sample_count].time_us = time_us;
		samples[sample_count].fluid_mv = values[0];
		sample_count++;
	}
}

void measure_observe_state(uint64_t time_us, const struct measure_state *state)
{
	if (change_count < ARRAY_SIZE(changes)) {
		changes[change_count].time_us = time_us;
		changes[change_count].state = *state;
		change_count++;
	}
}

static uint64_t now_us(void)
{
	return k_ticks_to_us_floor64(k_uptime_ticks());
}

static void before(void *fixture)
{
	struct measure_state state;

	ARG_UNUSED(fixture);

	measure_stop();
	signals_reset();
	/* After a fault, the next try comes after one second. */
	do {
		k_msleep(5 * PERIOD_MS);
		measure_get(&state);
	} while (state.fault != MEASURE_FAULT_NONE);
	sample_count = 0;
	change_count = 0;
}

ZTEST_SUITE(measure_observer, NULL, NULL, before, NULL, NULL);

ZTEST(measure_observer, test_each_sample_without_a_recording)
{
	k_msleep(1000);

	zassert_within(sample_count, 1000 / PERIOD_MS, 1, "%zu", sample_count);
	zassert_equal(change_count, 0, "nothing changed");
	for (size_t i = 1; i < sample_count; i++) {
		int64_t error =
			samples[i].time_us - samples[0].time_us - i * PERIOD_MS * USEC_PER_MSEC;

		zassert_true(llabs(error) <= PRECISION, "sample %zu: %lld us", i, error);
	}
}

ZTEST(measure_observer, test_a_recording_is_a_window)
{
	uint64_t command_us = now_us();
	size_t inside = 0;

	zassert_ok(measure_start(500, NULL));
	k_msleep(700);

	zassert_equal(change_count, 2, "%zu", change_count);
	zassert_equal(changes[0].state.activity, MEASURE_RECORDING);
	zassert_within(changes[0].time_us, command_us, PRECISION);
	zassert_equal(changes[1].state.activity, MEASURE_IDLE);
	zassert_equal(changes[1].state.result, MEASURE_FINISHED);
	for (size_t i = 0; i < sample_count; i++) {
		inside += samples[i].time_us >= changes[0].time_us &&
					  samples[i].time_us <= changes[1].time_us
				  ? 1
				  : 0;
	}
	zassert_equal(inside, 500 / PERIOD_MS, "%zu", inside);
}

/* A message of the zbus channel would show only the last state. */
ZTEST(measure_observer, test_no_change_is_missing)
{
	for (int i = 0; i < 3; i++) {
		zassert_ok(measure_start(1000, NULL));
		measure_stop();
	}
	zassert_equal(change_count, 6, "%zu", change_count);
	for (size_t i = 0; i < change_count; i++) {
		zassert_equal(changes[i].state.activity,
			      i % 2 == 0 ? MEASURE_RECORDING : MEASURE_IDLE);
	}
}

ZTEST(measure_observer, test_the_detector_changes_with_its_sample)
{
	k_msleep(100);
	signals_set_fluid(100);
	k_msleep(100);

	zassert_equal(change_count, 1, "%zu", change_count);
	zassert_true(changes[0].state.fluid);
	for (size_t i = 0; i < sample_count; i++) {
		if (samples[i].fluid_mv >= FLUID_ON) {
			zassert_equal(samples[i].time_us, changes[0].time_us);
			return;
		}
	}
	ztest_test_fail();
}

ZTEST(measure_observer, test_fault_and_its_end)
{
	uint64_t failed_us;

	k_msleep(100);
	zassert_ok(measure_start(5000, NULL));
	signals_fail_adc(true);
	failed_us = now_us();
	k_msleep(300);

	/* The start, then the fault. It also ends the recording. */
	zassert_equal(change_count, 2, "%zu", change_count);
	zassert_equal(changes[1].state.fault, MEASURE_FAULT_ADC);
	zassert_equal(changes[1].state.activity, MEASURE_IDLE);
	zassert_within(changes[1].time_us, failed_us, 12 * PERIOD_MS * USEC_PER_MSEC);

	sample_count = 0;
	signals_fail_adc(false);
	k_msleep(1100);
	zassert_equal(change_count, 3, "%zu", change_count);
	zassert_equal(changes[2].state.fault, MEASURE_FAULT_NONE);
	zassert_equal(changes[2].time_us, samples[0].time_us);
}
