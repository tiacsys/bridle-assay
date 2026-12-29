/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdlib.h>

#include <zephyr/drivers/gpio/gpio_emul.h>
#include <zephyr/kernel.h>
#include <zephyr/ztest.h>

#include <bridle_assay/heater.h>
#include <bridle_assay/heater_plant.h>

#include "blocking_sensor.h"

#define HEATER         DT_NODELABEL(heater)
#define LIMIT          DT_PROP(HEATER, max_temperature_millicelsius)
#define TOLERANCE      DT_PROP(HEATER, tolerance_millicelsius)
#define PERIOD         CONFIG_BRIDLE_ASSAY_HEATER_PERIOD_MS
#define ROOM           20000
/* The default priority of the shell with the heater. */
#define SHELL_PRIORITY 13

#define PLANT  DT_INST(0, tiac_assay_heater_plant)
#define RATE   DT_PROP(PLANT, heating_rate_millicelsius_per_second)
#define TAU_MS DT_PROP(PLANT, cooling_time_constant_ms)

/* This build has the sensor whose measurement can hang. */
#define HAS_BLOCKING_SENSOR DT_HAS_COMPAT_STATUS_OKAY(vnd_blocking_sensor)

static const struct gpio_dt_spec element = GPIO_DT_SPEC_GET(HEATER, heater_gpios);

static struct heater_state last_message;
static int messages;

/* What the listener does with the next message. */
static enum {
	LISTEN,
	BLOCK,
	SPIN,
	SWITCH_OFF,
} listener_action;
static bool listener_blocked;
static K_SEM_DEFINE(unblock, 0, 1);

static void listen(const struct zbus_channel *chan)
{
	const struct heater_state *message = zbus_chan_const_msg(chan);

	last_message = *message;
	messages++;

	if (listener_action == BLOCK) {
		listener_action = LISTEN;
		listener_blocked = true;
		(void)k_sem_take(&unblock, K_FOREVER);
		listener_blocked = false;
	} else if (listener_action == SPIN) {
		while (listener_action == SPIN) {
			k_busy_wait(100);
		}
	} else if (listener_action == SWITCH_OFF && message->on) {
		listener_action = LISTEN;
		heater_off();
	}
}
ZBUS_LISTENER_DEFINE(test_listener, listen);
ZBUS_CHAN_ADD_OBS(heater_chan, test_listener, 0);

static struct heater_state get(void)
{
	struct heater_state state;

	heater_get(&state);
	return state;
}

static int element_level(void)
{
	return gpio_emul_output_get(element.port, element.pin);
}

static void wait_periods(int count)
{
	k_msleep(count * PERIOD + PERIOD / 2);
}

static void wait_reached(int32_t timeout_ms)
{
	int64_t end = k_uptime_get() + timeout_ms;

	while (!get().reached) {
		zassert_true(k_uptime_get() < end, "not reached, temperature %d",
			     get().temperature_mc);
		k_msleep(10);
	}
}

static bool has_sensor(void)
{
	/* The tests of the normal heater do not run with the test sensor. */
	return !HAS_BLOCKING_SENSOR && get().fault != HEATER_FAULT_DEVICE;
}

static void before(void *fixture)
{
	ARG_UNUSED(fixture);

	/* Without its sensor, and with the test sensor, only few tests run. */
	if (!has_sensor()) {
		return;
	}

	listener_action = LISTEN;
	if (listener_blocked) {
		k_sem_give(&unblock);
	}
	heater_off();
	heater_plant_fail_sensor(false);
	heater_plant_set_temperature(ROOM);
	wait_periods(2);
}

ZTEST(heater, test_reaches_and_holds)
{
	if (!has_sensor()) {
		ztest_test_skip();
	}

	zassert_ok(heater_set(37000));
	wait_reached(20000);

	for (int i = 0; i < 500; i++) {
		k_msleep(10);
		zassert_true(get().reached);
		zassert_within(heater_plant_get_temperature(), 37000, TOLERANCE);
	}
}

ZTEST(heater, test_state_changes_before_return)
{
	if (!has_sensor()) {
		ztest_test_skip();
	}

	zassert_ok(heater_set(37000));
	zassert_equal(get().target_mc, 37000);
	zassert_true(get().on);
	zassert_false(get().reached);
	/* The command wakes the control thread: no wait for the next period. */
	k_msleep(20);
	zassert_equal(element_level(), 1);
	wait_reached(20000);

	/* "reached" refers to the new target. */
	zassert_ok(heater_set(50000));
	zassert_false(get().reached);
	zassert_ok(heater_set(get().temperature_mc));
	zassert_true(get().reached);

	/* A heater that is off has not reached a target. */
	heater_off();
	zassert_false(get().reached);
}

ZTEST(heater, test_rejects_targets_out_of_range)
{
	if (!has_sensor()) {
		ztest_test_skip();
	}

	zassert_true(heater_max_target() < LIMIT);
	zassert_ok(heater_set(30000));

	zassert_true(heater_min_target() > ROOM);
	zassert_equal(heater_set(heater_min_target() - 1), -ERANGE);
	zassert_equal(heater_set(heater_max_target() + 1), -ERANGE);
	zassert_equal(heater_set(LIMIT + 1), -ERANGE);
	zassert_equal(heater_set(-1), -ERANGE);
	zassert_equal(heater_set(INT32_MAX), -ERANGE);
	zassert_equal(get().target_mc, 30000);
	zassert_true(get().on);

	zassert_ok(heater_set(heater_min_target()));
	zassert_ok(heater_set(heater_max_target()));
}

ZTEST(heater, test_stays_below_the_limit)
{
	if (!has_sensor()) {
		ztest_test_skip();
	}

	int32_t highest = 0;

	heater_plant_set_temperature(heater_max_target() - 5000);
	wait_periods(2);
	zassert_ok(heater_set(heater_max_target()));

	for (int i = 0; i < 1000; i++) {
		k_msleep(5);
		highest = MAX(highest, heater_plant_get_temperature());
	}

	zassert_true(highest <= LIMIT, "highest temperature %d", highest);
	zassert_true(highest > heater_max_target() - TOLERANCE, "highest temperature %d", highest);
	zassert_equal(get().fault, HEATER_FAULT_NONE);
}

ZTEST(heater, test_off)
{
	if (!has_sensor()) {
		ztest_test_skip();
	}

	zassert_ok(heater_set(60000));
	wait_periods(5);

	heater_off();
	/* No wait: the command switches the element off itself. */
	zassert_equal(element_level(), 0);
	zassert_false(get().on);
	zassert_false(get().reached);

	k_msleep(20);
	zassert_equal(element_level(), 0);

	int32_t temperature = heater_plant_get_temperature();

	k_msleep(1000);
	zassert_equal(element_level(), 0);
	zassert_true(heater_plant_get_temperature() < temperature);
}

ZTEST(heater, test_sensor_failure)
{
	if (!has_sensor()) {
		ztest_test_skip();
	}

	zassert_ok(heater_set(37000));
	wait_periods(2);
	zassert_equal(element_level(), 1);

	heater_plant_fail_sensor(true);
	wait_periods(1);
	zassert_equal(element_level(), 0);
	zassert_equal(get().fault, HEATER_FAULT_SENSOR);
	zassert_false(get().on);
	zassert_false(get().reached);
	zassert_equal(heater_set(37000), -EIO);
	wait_periods(3);
	zassert_equal(element_level(), 0);

	heater_plant_fail_sensor(false);
	wait_periods(1);
	zassert_equal(get().fault, HEATER_FAULT_NONE);
	/* The heater does not start again on its own. */
	zassert_false(get().on);
	zassert_equal(element_level(), 0);
	zassert_ok(heater_set(37000));
}

ZTEST(heater, test_trip_stays_until_the_next_command)
{
	if (!has_sensor()) {
		ztest_test_skip();
	}

	zassert_ok(heater_set(37000));
	heater_plant_fail_sensor(true);
	wait_periods(1);
	heater_plant_fail_sensor(false);
	wait_periods(1);
	zassert_equal(get().fault, HEATER_FAULT_NONE);
	zassert_equal(get().trip, HEATER_FAULT_SENSOR);
	zassert_ok(heater_set(37000));
	zassert_equal(get().trip, HEATER_FAULT_NONE);

	/* A heater that is off has nothing to trip. */
	heater_off();
	heater_plant_fail_sensor(true);
	wait_periods(1);
	zassert_equal(get().trip, HEATER_FAULT_NONE);
	heater_plant_fail_sensor(false);
	wait_periods(1);
}

ZTEST(heater, test_overtemperature)
{
	if (!has_sensor()) {
		ztest_test_skip();
	}

	zassert_ok(heater_set(37000));
	/* The model cools until the next measurement. */
	heater_plant_set_temperature(LIMIT + 5000);
	wait_periods(1);
	zassert_equal(get().fault, HEATER_FAULT_OVERTEMPERATURE);
	zassert_false(get().on);
	zassert_equal(element_level(), 0);
	zassert_equal(heater_set(37000), -EIO);

	heater_plant_set_temperature(ROOM);
	wait_periods(1);
	zassert_equal(get().fault, HEATER_FAULT_NONE);
	zassert_ok(heater_set(37000));
}

ZTEST(heater, test_channel)
{
	if (!has_sensor()) {
		ztest_test_skip();
	}

	zassert_ok(heater_set(37000));
	k_msleep(20);
	zassert_equal(last_message.target_mc, 37000);
	zassert_true(last_message.on);

	heater_off();
	k_msleep(20);
	zassert_false(last_message.on);

	/* With a failed sensor, the state stays the same. */
	heater_plant_fail_sensor(true);
	wait_periods(1);
	zassert_equal(last_message.fault, HEATER_FAULT_SENSOR);

	int count = messages;

	wait_periods(3);
	zassert_equal(messages, count, "message without a change");
}

ZTEST(heater, test_listener_that_blocks)
{
	int32_t highest = 0;
	int32_t start = heater_max_target() - 5000;

	if (!has_sensor()) {
		ztest_test_skip();
	}

	heater_plant_set_temperature(start);
	wait_periods(2);
	listener_action = BLOCK;
	zassert_ok(heater_set(heater_max_target()));
	k_msleep(20);
	zassert_true(listener_blocked);

	for (int i = 0; i < 1000; i++) {
		k_msleep(5);
		highest = MAX(highest, heater_plant_get_temperature());
	}
	zassert_true(listener_blocked);
	zassert_true(highest <= LIMIT, "highest temperature %d", highest);
	zassert_true(highest > start, "the heater did not heat");

	/* The commands and the reaction to a fault still work. */
	heater_off();
	k_msleep(20);
	zassert_equal(element_level(), 0);
	zassert_ok(heater_set(heater_max_target()));
	heater_plant_fail_sensor(true);
	wait_periods(1);
	zassert_equal(get().fault, HEATER_FAULT_SENSOR);
	zassert_equal(element_level(), 0);
}

ZTEST(heater, test_listener_may_call_the_heater)
{
	if (!has_sensor()) {
		ztest_test_skip();
	}

	listener_action = SWITCH_OFF;
	zassert_ok(heater_set(37000));
	wait_periods(1);
	zassert_false(get().on);
	zassert_equal(element_level(), 0);
}

static void call_the_heater(void *p1, void *p2, void *p3)
{
	struct heater_state state;

	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	while (true) {
		(void)heater_set(37000);
		heater_get(&state);
		heater_off();
		/* Lets the time go on in native_sim. */
		k_busy_wait(100);
	}
}

static K_THREAD_STACK_DEFINE(caller_stack, 1024);
static struct k_thread caller_thread;

ZTEST(heater, test_aborted_caller)
{
	if (!has_sensor()) {
		ztest_test_skip();
	}

	for (int i = 0; i < 50; i++) {
		k_tid_t caller = k_thread_create(
			&caller_thread, caller_stack, K_THREAD_STACK_SIZEOF(caller_stack),
			call_the_heater, NULL, NULL, NULL, K_PRIO_PREEMPT(5), 0, K_NO_WAIT);

		k_usleep(1000 + i * 370);
		k_thread_abort(caller);
	}

	zassert_ok(heater_set(37000));
	wait_reached(20000);
	heater_off();
	k_msleep(20);
	zassert_equal(element_level(), 0);
}

/* Wait until the model has a new value, and give the time of it. */
static int32_t next_temperature(int64_t *uptime_ms)
{
	int32_t old = heater_plant_get_temperature();
	int32_t new;

	do {
		k_msleep(1);
		new = heater_plant_get_temperature();
	} while (new == old);
	*uptime_ms = k_uptime_get();

	return new;
}

/* Rate of the model in m°C/s over some time, and the mean temperature. */
static int32_t measure_rate(int32_t duration_ms, int32_t *mean_mc)
{
	int64_t start_ms;
	int64_t end_ms;
	int32_t start = next_temperature(&start_ms);

	k_msleep(duration_ms);

	int32_t end = next_temperature(&end_ms);

	*mean_mc = (start + end) / 2;

	return (int32_t)((end - start) * INT64_C(1000) / (end_ms - start_ms));
}

ZTEST(heater, test_model_has_the_rates_of_devicetree)
{
	int32_t mean;

	if (!has_sensor()) {
		ztest_test_skip();
	}

	/* Heating by 30 K, less the cooling at the mean temperature. */
	zassert_ok(heater_set(heater_max_target()));
	k_msleep(20);

	int32_t rate = measure_rate(30000 * 1000 / RATE, &mean);
	int32_t expected = RATE - (mean - ROOM) * INT64_C(1000) / TAU_MS;

	zassert_within(rate, expected, expected / 20, "heating %d, expected %d", rate, expected);

	heater_off();
	heater_plant_set_temperature(80000);
	k_msleep(20);
	rate = measure_rate(3000, &mean);
	expected = -(int32_t)((mean - ROOM) * INT64_C(1000) / TAU_MS);
	zassert_within(rate, expected, -expected / 20, "cooling %d, expected %d", rate, expected);
}

ZTEST(heater, test_off_while_the_sensor_hangs)
{
	if (!HAS_BLOCKING_SENSOR) {
		ztest_test_skip();
	}

	zassert_ok(heater_set(37000));
	k_msleep(20);
	zassert_equal(element_level(), 1);

	blocking_sensor_block(true);
	wait_periods(3);
	zassert_equal(element_level(), 1, "the control thread does not hang");

	heater_off();
	zassert_equal(element_level(), 0);

	/* Only the control thread switches on, and it hangs. */
	zassert_ok(heater_set(37000));
	wait_periods(3);
	zassert_equal(element_level(), 0);
	heater_off();

	blocking_sensor_block(false);
	wait_periods(2);
	zassert_equal(element_level(), 0, "switched on after heater_off()");
}

static int shell_runs;

/* Stands for the shell: the priority that the heater gives it. */
static void like_the_shell(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	while (true) {
		k_msleep(10);
		shell_runs++;
	}
}

static K_THREAD_STACK_DEFINE(shell_stack, 1024);
static struct k_thread shell_thread;

ZTEST(heater, test_listener_that_spins)
{
	if (!has_sensor()) {
		ztest_test_skip();
	}

	k_tid_t shell =
		k_thread_create(&shell_thread, shell_stack, K_THREAD_STACK_SIZEOF(shell_stack),
				like_the_shell, NULL, NULL, NULL, SHELL_PRIORITY, 0, K_NO_WAIT);

	listener_action = SPIN;
	zassert_ok(heater_set(37000));
	k_msleep(100);
	shell_runs = 0;
	k_msleep(1000);

	int runs = shell_runs;

	listener_action = LISTEN;
	k_thread_abort(shell);
	zassert_true(runs > 10, "the thread ran %d times", runs);
}

ZTEST(heater, test_element_is_an_output_and_off_at_start)
{
	gpio_flags_t flags;

	/* Also without a sensor. */
	zassert_ok(gpio_emul_flags_get(element.port, element.pin, &flags));
	zassert_true(flags & GPIO_OUTPUT, "element not configured");
	if (!has_sensor()) {
		zassert_equal(element_level(), 0);
	}
}

ZTEST(heater, test_refuses_without_sensor)
{
	if (get().fault != HEATER_FAULT_DEVICE) {
		ztest_test_skip();
	}

	zassert_equal(heater_set(37000), -EIO);
	heater_off();
	wait_periods(2);
	zassert_false(get().on);
	zassert_equal(get().fault, HEATER_FAULT_DEVICE);
}

ZTEST_SUITE(heater, NULL, NULL, before, NULL, NULL);
