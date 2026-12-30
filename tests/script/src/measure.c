/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdlib.h>

#include <zephyr/kernel.h>
#include <zephyr/ztest.h>

#include <bridle/script/lua.h>

#include <bridle_assay/heater.h>
#include <bridle_assay/heater_plant.h>
#include <bridle_assay/measure.h>
#include <bridle_assay/pump.h>
#include <bridle_assay/signals.h>

#include "script_test.h"

#define WAIT "wait_until(measure.finished, {timeout = 70})\n"

/* Samples that a listener got since the start of the test. */
static uint32_t got;
static int64_t fluid_at;

static void on_block(const struct zbus_channel *chan)
{
	const struct measure_block *block = zbus_chan_const_msg(chan);

	got += block->samples;
}

ZBUS_LISTENER_DEFINE(test_block_listener, on_block);
ZBUS_CHAN_ADD_OBS(measure_block_chan, test_block_listener, 0);

static void bring_fluid(struct k_work *work)
{
	ARG_UNUSED(work);

	fluid_at = k_uptime_get();
	signals_set_fluid(100);
}

static K_WORK_DELAYABLE_DEFINE(fluid_work, bring_fluid);

/*
 * The table "lab" is the emulated hardware, and somebody else who records
 * without the script binding, for example with the shell.
 */
static int l_lab_fluid_after(lua_State *L)
{
	k_work_schedule(&fluid_work, K_MSEC(luaL_checkinteger(L, 1)));

	return 0;
}

/* Milliseconds since the fluid came. */
static int l_lab_delay(lua_State *L)
{
	lua_pushinteger(L, (lua_Integer)(k_uptime_get() - fluid_at));

	return 1;
}

static int l_lab_fail_adc(lua_State *L)
{
	ARG_UNUSED(L);

	signals_fail_adc(true);

	return 0;
}

static int l_lab_start(lua_State *L)
{
	(void)measure_start(luaL_checkinteger(L, 1), NULL);

	return 0;
}

static int l_lab_stop(lua_State *L)
{
	ARG_UNUSED(L);

	measure_stop();

	return 0;
}

static const luaL_Reg lab_funcs[] = {
	{"delay", l_lab_delay}, {"fail_adc", l_lab_fail_adc}, {"fluid_after", l_lab_fluid_after},
	{"start", l_lab_start}, {"stop", l_lab_stop},         {NULL, NULL},
};

SCRIPT_LUA_LIB_DEFINE(lab, lab_funcs);

static struct measure_state get(void)
{
	struct measure_state s;

	measure_get(&s);

	return s;
}

static void done(const char *text)
{
	start(text);
	expect_end(SCRIPT_DONE, 80000);
}

static void before(void *fixture)
{
	ARG_UNUSED(fixture);

	abort_script();
	/* Only the measuring service wakes a waiting script. */
	pump_stop();
	heater_off();
	heater_plant_set_temperature(20000);
	(void)k_work_cancel_delayable(&fluid_work);
	measure_stop();
	signals_reset();
	/* After a fault, the next try comes after one second. */
	for (int i = 0; i < 200 && get().fault != MEASURE_FAULT_NONE; i++) {
		k_msleep(10);
	}
	k_msleep(50);
	got = 0;
}

ZTEST_SUITE(measure_script, NULL, NULL, before, NULL, NULL);

ZTEST(measure_script, test_the_script_of_the_issue)
{
	int64_t begin = k_uptime_get();

	done("measure.start(60)\n" WAIT "print(measure.missed())");
	zassert_str_equal(output, "0");
	zassert_equal(got, 60 * MSEC_PER_SEC / CONFIG_BRIDLE_ASSAY_MEASURE_PERIOD_MS, "%u", got);
	zassert_within(k_uptime_get() - begin, 60000, 100);
}

ZTEST(measure_script, test_fluid_wakes_the_script)
{
	done("assert(measure.fluid() == false)\n"
	     "lab.fluid_after(500)\n"
	     "wait_until(measure.fluid, {timeout = 5})\n"
	     "assert(lab.delay() <= 30, lab.delay())\n");
}

ZTEST(measure_script, test_values_in_millivolts)
{
	signals_set_noise(0, 1);
	k_msleep(30);
	done("print(measure.value('fluid'))");
	zassert_within(strtol(output, NULL, 10), 400, 2, "%s", output);
	done("local a = measure.value('signal-a') assert(a >= 498 and a <= 2500, a)");
	expect_error("measure.value('nothing')", "t:1: measure: there is no channel 'nothing'");
	expect_error("measure.value()", "bad argument #1 to 'value'");
}

ZTEST(measure_script, test_refused_arguments)
{
	expect_error("measure.start(0)", "t:1: measure: the duration must be from 0.01 to 86400 s");
	expect_error("measure.start(0.004)", "the duration must be");
	expect_error("measure.start(-1)", "the duration must be");
	expect_error("measure.start(86401)", "the duration must be");
	expect_error("measure.start(0/0)", "the duration must be");
	expect_error("measure.start(1e30)", "the duration must be");
	expect_error("measure.start('long')", "number expected");
	expect_error("measure.start(1, 1)", "too many arguments");
	expect_error("measure.stop(1)", "too many arguments");
	expect_error("measure.finished(1)", "too many arguments");
	expect_error("measure.missed(1)", "too many arguments");
	expect_error("measure.fluid(1)", "too many arguments");
	expect_error("measure.value('fluid', 1)", "too many arguments");
	zassert_equal(get().activity, MEASURE_IDLE);
}

ZTEST(measure_script, test_only_the_own_recording_counts)
{
	expect_error("measure.finished()", "t:1: measure: this script started no recording");
	expect_error("lab.start(50)\nmeasure.missed()", "this script started no recording");
	measure_stop();
	expect_error("lab.start(1000)\nmeasure.start(1)", "t:2: measure: a recording runs");
	measure_stop();
	/* The own one ran to its end. A later one does not change this. */
	done("measure.start(0.05)\nsleep(0.1) lab.start(1000)\n"
	     "assert(measure.finished() == true)\n");
}

ZTEST(measure_script, test_somebody_else_stops_the_recording)
{
	expect_error("measure.start(5)\nsleep(0.1) lab.stop()\n" WAIT,
		     "t:3: measure: somebody else stopped the recording");
	/* The script did not ask. The next recording raises the error, once. */
	done("measure.start(5) sleep(0.1) lab.stop()\n"
	     "local ok, e = pcall(measure.start, 0.1)\n"
	     "assert(not ok and e:find('somebody else stopped'), e)\n"
	     "measure.start(0.1)\n" WAIT);
}

ZTEST(measure_script, test_recording_of_anybody)
{
	done("assert(measure.recording() == false)\n"
	     "lab.start(1000)\n"
	     "assert(measure.recording() == true)\n"
	     "measure.stop()\n"
	     "assert(measure.recording() == false)\n");
	expect_error("measure.recording(1)", "too many arguments");
}

ZTEST(measure_script, test_own_stop)
{
	done("measure.start(5)\nsleep(0.1) measure.stop()\n"
	     "assert(measure.finished() == true)\n"
	     "measure.start(0.1)\n" WAIT);
}

ZTEST(measure_script, test_adc_fault)
{
	expect_error("measure.start(5)\nsleep(0.1) lab.fail_adc()\n" WAIT,
		     "t:3: measure: the recording failed, the ADC gave no samples");
	/* "No fluid" would be wrong: nobody knows. */
	expect_error("measure.fluid()", "t:1: measure: the ADC gives no samples");
	expect_error("measure.value('fluid')", "t:1: measure: the ADC gives no samples");
	expect_error("measure.start(1)", "t:1: measure: the ADC gives no samples");
	before(NULL);
	/* A script that waits for fluid gets the error at once. */
	expect_error("sleep(0.1) lab.fail_adc()\nwait_until(measure.fluid)",
		     "measure: the ADC gives no samples");
}
