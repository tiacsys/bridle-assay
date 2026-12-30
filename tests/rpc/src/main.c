/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The methods for a program on a PC, and what the device does when the program
 * is gone. See the files *_rpc.c in subsys.
 */

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/shell/shell.h>
#include <zephyr/shell/shell_dummy.h>
#include <zephyr/ztest.h>

#include <bridle/rpc/rpc.h>
#include <bridle/script/script.h>

#include <bridle_assay/heater.h>
#include <bridle_assay/heater_plant.h>
#include <bridle_assay/measure.h>
#include <bridle_assay/pump.h>
#include <bridle_assay/tube.h>

#include "client.h"

/* The module that the application declares, for src/outputs_off.c. */
LOG_MODULE_REGISTER(bridle_assay, CONFIG_BRIDLE_ASSAY_LOG_LEVEL);

#define SESSION_MS (CONFIG_RPC_ALIVE_INTERVAL_MS * CONFIG_RPC_ALIVE_MISSED)

/* Call a method that must succeed. */
#define CALL(...) zassert_equal(client_call(__VA_ARGS__), 0, "%s", error_reason())

/* Call a method that must give this error. */
#define REFUSED(error, ...) zassert_equal(client_call(__VA_ARGS__), error, "%s", error_reason())

#define assert_text(name, expected)                                                                \
	zassert_str_equal(result_text(name), expected, "%s is %s", name, result_text(name))

/* ---- The other users of the device ---- */

static void shell(const char *command)
{
	zassert_ok(shell_execute_cmd(shell_backend_dummy_get_ptr(), command), "%s", command);
}

static K_SEM_DEFINE(ended, 0, 1);
static enum script_result result;

/* The values of the parameter "volume" of the last run */
static double volume_of_run;

static void on_params(const struct script *script, const struct script_param *params, size_t count)
{
	ARG_UNUSED(script);

	for (size_t i = 0; i < count; i++) {
		if (strcmp(params[i].name, "volume") == 0) {
			volume_of_run = params[i].type == SCRIPT_PARAM_INTEGER
						? (double)params[i].integer
						: params[i].number;
		}
	}
}

SCRIPT_LISTENER_PARAMS_DEFINE(zz_test_params, on_params);

static void on_ended(const struct script_report *report)
{
	result = report->result;
	k_sem_give(&ended);
}

/* The name sorts after the listeners of the bindings and of the application. */
SCRIPT_LISTENER_DEFINE(zz_test_ended, NULL, on_ended);

static void start_script(const char *text)
{
	static struct script script = {.name = "t"};

	script.text = text;
	script.size = strlen(text);
	k_sem_reset(&ended);
	zassert_ok(script_start(&script));
}

static void end_script(enum script_result expected)
{
	zassert_ok(k_sem_take(&ended, K_SECONDS(60)), "the script does not end");
	zassert_equal(result, expected, "%s", script_result_name(result));
}

static void wait_for_pump(void)
{
	struct pump_state state;

	for (int i = 0; i < 6000; i++) {
		pump_get(&state);
		if (state.activity == PUMP_IDLE) {
			return;
		}
		k_msleep(10);
	}
	zassert_unreachable("the pump does not stop");
}

static struct pump_state pump_now(void)
{
	struct pump_state state;

	pump_get(&state);

	return state;
}

static struct heater_state heater_now(void)
{
	struct heater_state state;

	heater_get(&state);

	return state;
}

/* The heater is on, and its element gets power after a moment. */
static void assert_heating(int32_t target_mc)
{
	zassert_true(heater_now().on);
	zassert_equal(heater_now().target_mc, target_mc);
}

static void assert_heater_off(void)
{
	zassert_false(heater_now().on);
	zassert_false(heater_plant_element_is_on());
}

/* The three ways to be gone */
static void lose_by_new_session(void)
{
	client_open();
}

static void lose_by_silence(void)
{
	client_disconnect();
	k_msleep(SESSION_MS + 1000);
	client_open();
}

static void (*const ways[])(void) = {lose_by_new_session, lose_by_silence, client_bye};

static void before(void *fixture)
{
	ARG_UNUSED(fixture);

	if (script_running() != NULL) {
		(void)script_abort();
		(void)k_sem_take(&ended, K_SECONDS(10));
	}
	/* A new session ends the one of the last test. */
	client_open();
	zassert_ok(heater_off());
	heater_plant_set_temperature(20000);
	measure_stop();
	(void)pump_stop();
	zassert_ok(pump_home(NULL));
	wait_for_pump();
	zassert_true(pump_now().homed);
	tube_insert(0);
	k_msleep(200);
}

ZTEST_SUITE(rpc, NULL, NULL, before, NULL, NULL);

/* ---- The methods ---- */

ZTEST(rpc, test_description)
{
	static const char *const reads[] = {
		"heater.status", "pump.result",     "pump.status",    "measure.result",
		"measure.value", "measure.channel", "measure.status",
	};
	static const char *const controls[] = {
		"heater.set", "heater.off",    "pump.home",    "pump.move",
		"pump.stop",  "measure.start", "measure.stop",
	};
	struct described item;
	char group[32] = "";
	char method[64];
	int found = 0;

	/* Each item fits into a message, also with all its help texts. */
	for (uint32_t i = 0; i < client_items(); i++) {
		client_describe(i, &item);
		if (strcmp(item.access, "group") == 0) {
			strcpy(group, item.name);
			continue;
		}
		snprintf(method, sizeof(method), "%s.%s", group, item.name);
		ARRAY_FOR_EACH(reads, j) {
			if (strcmp(method, reads[j]) == 0) {
				zassert_str_equal(item.access, "reads", "%s", method);
				found++;
			}
		}
		ARRAY_FOR_EACH(controls, j) {
			if (strcmp(method, controls[j]) == 0) {
				zassert_str_equal(item.access, "controls", "%s", method);
				found++;
			}
		}
	}
	zassert_equal(found, ARRAY_SIZE(reads) + ARRAY_SIZE(controls), "%d methods", found);
}

/* Read the description of a method, to use its limits. */
static void describe(const char *group, const char *method)
{
	struct described item;
	bool in_group = false;

	for (uint32_t i = 0; i < client_items(); i++) {
		client_describe(i, &item);
		if (strcmp(item.access, "group") == 0) {
			in_group = strcmp(item.name, group) == 0;
		} else if (in_group && strcmp(item.name, method) == 0) {
			return;
		}
	}
	zassert_unreachable("no method %s.%s", group, method);
}

ZTEST(rpc, test_heater)
{
	double min;
	double max;

	describe("heater", "set");
	min = described_limit("target", "min");
	max = described_limit("target", "max");
	zassert_within(min, heater_min_target() / 1000.0, 0.001);
	zassert_within(max, heater_max_target() / 1000.0, 0.001);

	/* The limits that a program reads are accepted. */
	CALL("heater.set", "target=%d.%03d", (int)min, (int)lround(min * 1000) % 1000);
	assert_heating(heater_min_target());
	CALL("heater.set", "target=%d.%03d", (int)max, (int)lround(max * 1000) % 1000);
	assert_heating(heater_max_target());
	REFUSED(RPC_ERROR_OUT_OF_RANGE, "heater.set", "target=%d.0", (int)max + 1);
	REFUSED(RPC_ERROR_OUT_OF_RANGE, "heater.set", "target=%d", (int)min - 1);

	/* Rounded to the next millidegree */
	CALL("heater.set", "target=37.0006");
	assert_heating(37001);

	k_msleep(500);
	CALL("heater.status", "");
	zassert_true(result_bool("on"));
	zassert_false(result_bool("reached"));
	zassert_within(result_number("target"), 37.001, 0.0001);
	zassert_within(result_number("temperature"), 22.0, 1.0);
	assert_text("fault", "none");
	assert_text("trip", "none");

	CALL("heater.off", "");
	assert_heater_off();

	heater_plant_fail_sensor(true);
	k_msleep(500);
	REFUSED(RPC_ERROR_FAILED, "heater.set", "target=37");
	zassert_str_equal(error_reason(), "heater: sensor failure");
	CALL("heater.status", "");
	zassert_true(result_is_null("temperature"));
	assert_text("fault", "sensor failure");
	heater_plant_fail_sensor(false);
	k_msleep(500);
}

ZTEST(rpc, test_pump)
{
	uint32_t homing;
	uint32_t command;

	CALL("pump.home", "");
	homing = (uint32_t)result_number("command");
	wait_for_pump();
	CALL("pump.result", "command=%u", homing);
	assert_text("result", "finished");

	CALL("pump.move", "volume=2 rate=1");
	command = (uint32_t)result_number("command");
	zassert_equal(command, homing + 1);
	CALL("pump.result", "command=%u", command);
	assert_text("result", "running");
	REFUSED(RPC_ERROR_BUSY, "pump.move", "volume=1");
	REFUSED(RPC_ERROR_BUSY, "pump.home", "");
	k_msleep(1000);
	CALL("pump.status", "");
	assert_text("activity", "moving");
	zassert_within(result_number("volume"), 1.0, 0.1);
	wait_for_pump();
	CALL("pump.status", "");
	assert_text("activity", "idle");
	assert_text("result", "finished");
	zassert_true(result_bool("finished"));
	zassert_within(result_number("volume"), 2.0, 0.0001);
	zassert_within(result_number("moved"), 2.0, 0.0001);
	zassert_equal(result_number("command"), command);
	zassert_equal(result_number("ended"), command);

	REFUSED(RPC_ERROR_OUT_OF_RANGE, "pump.move", "volume=-3");
	REFUSED(RPC_ERROR_OUT_OF_RANGE, "pump.move", "volume=0.0001");

	/* The result of an old command stays for some commands. */
	for (int i = 0; i < 8; i++) {
		CALL("pump.move", "volume=0.01");
		wait_for_pump();
	}
	CALL("pump.result", "command=%u", command);
	assert_text("result", "replaced");
	zassert_equal(result_number("latest"), command + 8);
	REFUSED(RPC_ERROR_NOT_FOUND, "pump.result", "command=0");
	REFUSED(RPC_ERROR_NOT_FOUND, "pump.result", "command=%u", command + 9);

	CALL("pump.move", "volume=-1 rate=0.5");
	command = (uint32_t)result_number("command");
	CALL("pump.stop", "");
	CALL("pump.result", "command=%u", command);
	assert_text("result", "stopped");

	/* A stopped homing leaves the pump not homed. */
	CALL("pump.home", "");
	CALL("pump.stop", "");
	CALL("pump.status", "");
	zassert_false(result_bool("homed"));
	zassert_true(result_is_null("volume"));
	REFUSED(RPC_ERROR_BAD_STATE, "pump.move", "volume=1");
}

ZTEST(rpc, test_pump_limits)
{
	double volume;
	double rate;
	double slowest;

	describe("pump", "move");
	volume = described_limit("volume", "max");
	rate = described_limit("rate", "max");
	slowest = described_limit("rate", "min");
	zassert_within(volume, pump_capacity() / 1000.0, 0.001);
	zassert_within(described_limit("volume", "min"), -volume, 0.001);
	zassert_within(rate, pump_max_rate() / 1000.0, 0.001);
	zassert_within(described_limit("rate", "default"), rate, 0.001);

	CALL("pump.move", "volume=%d.0 rate=%d.0", (int)volume, (int)rate);
	wait_for_pump();
	zassert_equal(pump_now().volume_ul, pump_capacity());
	CALL("pump.move", "volume=-%d.0", (int)volume);
	wait_for_pump();
	zassert_equal(pump_now().volume_ul, 0);
	zassert_within(slowest, 0.001, 0.00001);
	CALL("pump.move", "volume=0.001 rate=0.001");
	wait_for_pump();
	zassert_equal(pump_now().volume_ul, 1);
	REFUSED(RPC_ERROR_OUT_OF_RANGE, "pump.move", "volume=1 rate=%d.0", (int)rate + 1);
	REFUSED(RPC_ERROR_OUT_OF_RANGE, "pump.move", "volume=%d.0", (int)volume + 1);
}

ZTEST(rpc, test_measure)
{
	uint32_t recording;
	double min;
	double max;

	CALL("measure.start", "duration=0.5");
	recording = (uint32_t)result_number("recording");
	CALL("measure.result", "recording=%u", recording);
	assert_text("result", "running");
	REFUSED(RPC_ERROR_BUSY, "measure.start", "duration=1");
	k_msleep(700);
	CALL("measure.result", "recording=%u", recording);
	assert_text("result", "finished");
	zassert_equal(result_number("latest"), recording);
	CALL("measure.status", "");
	assert_text("activity", "idle");
	assert_text("result", "finished");
	assert_text("fault", "none");
	zassert_false(result_bool("fluid"));
	zassert_equal(result_number("samples"), 500 / CONFIG_BRIDLE_ASSAY_MEASURE_PERIOD_MS);
	REFUSED(RPC_ERROR_NOT_FOUND, "measure.result", "recording=%u", recording + 1);

	CALL("measure.value", "channel=\"signal-a\"");
	(void)result_number("value");
	REFUSED(RPC_ERROR_NOT_FOUND, "measure.value", "channel=\"nothing\"");
	CALL("measure.channel", "index=0");
	assert_text("name", measure_channel_name(0));
	REFUSED(RPC_ERROR_NOT_FOUND, "measure.channel", "index=%u",
		(unsigned int)measure_channels());

	describe("measure", "start");
	min = described_limit("duration", "min");
	max = described_limit("duration", "max");
	zassert_within(min, CONFIG_BRIDLE_ASSAY_MEASURE_PERIOD_MS / 1000.0, 0.00001);
	zassert_within(max, MEASURE_MAX_DURATION_MS / 1000, 0.1);
	CALL("measure.start", "duration=0.%03d", (int)lround(min * 1000));
	k_msleep(100);
	CALL("measure.start", "duration=%d", (int)max);
	CALL("measure.stop", "");
	CALL("measure.status", "");
	assert_text("result", "stopped");
	REFUSED(RPC_ERROR_OUT_OF_RANGE, "measure.start", "duration=%d", (int)max + 1);
}

/* ---- The program is gone ---- */

ZTEST(rpc, test_gone_while_heating)
{
	ARRAY_FOR_EACH(ways, i) {
		CALL("heater.set", "target=60");
		k_msleep(500);
		zassert_true(heater_plant_element_is_on());
		ways[i]();
		assert_heater_off();
	}
}

ZTEST(rpc, test_back_in_time)
{
	CALL("heater.set", "target=60");
	CALL("pump.move", "volume=10 rate=0.5");
	client_disconnect();
	k_msleep(SESSION_MS / 2);
	zassert_true(client_resume());
	assert_heating(60000);
	zassert_equal(pump_now().activity, PUMP_MOVING);
}

ZTEST(rpc, test_gone_while_moving)
{
	ARRAY_FOR_EACH(ways, i) {
		uint32_t command;

		/* Longer than a session */
		CALL("pump.move", "volume=5 rate=0.1");
		command = (uint32_t)result_number("command");
		k_msleep(1000);
		ways[i]();
		zassert_equal(pump_now().activity, PUMP_IDLE);
		CALL("pump.result", "command=%u", command);
		assert_text("result", "stopped");
	}

	/* A homing stops too. */
	CALL("pump.move", "volume=1");
	wait_for_pump();
	CALL("pump.home", "");
	k_msleep(500);
	client_open();
	zassert_equal(pump_now().activity, PUMP_IDLE);
	zassert_false(pump_now().homed);
}

/* Lose the program a little before, at, and after the end of a movement. */
ZTEST(rpc, test_gone_at_the_end_of_a_move)
{
	static const int offsets[] = {-100, -20, -2, -1, 0, 1, 2, 20, 100};
	int finished = 0;
	int stopped = 0;

	ARRAY_FOR_EACH(offsets, i) {
		uint32_t command;

		zassert_ok(pump_home(NULL));
		wait_for_pump();
		CALL("pump.move", "volume=1 rate=1");
		command = (uint32_t)result_number("command");
		k_msleep(1000 + offsets[i]);
		client_open();
		zassert_equal(pump_now().activity, PUMP_IDLE);
		zassert_equal(pump_now().fault, PUMP_FAULT_NONE);
		CALL("pump.result", "command=%u", command);
		if (strcmp(result_text("result"), "finished") == 0) {
			zassert_equal(pump_now().volume_ul, 1000);
			finished++;
		} else {
			assert_text("result", "stopped");
			zassert_between_inclusive(pump_now().volume_ul, 850, 1000);
			stopped++;
		}
	}
	zassert_true(finished > 0 && stopped > 0, "%d finished, %d stopped", finished, stopped);
}

ZTEST(rpc, test_gone_while_recording)
{
	uint32_t recording;

	CALL("measure.start", "duration=2");
	recording = (uint32_t)result_number("recording");
	k_msleep(500);
	client_open();
	/* A recording has no output: it goes on. */
	CALL("measure.status", "");
	assert_text("activity", "recording");
	k_msleep(2000);
	CALL("measure.result", "recording=%u", recording);
	assert_text("result", "finished");
}

/* What the shell switched on stays as it is. */
ZTEST(rpc, test_shell_setting_stays)
{
	shell("heater set 40");
	shell("pump move 5000 500");
	client_open();
	assert_heating(40000);
	zassert_equal(pump_now().activity, PUMP_MOVING);
	shell("pump stop");

	/* The shell came after the program. */
	CALL("heater.set", "target=37");
	CALL("pump.move", "volume=0.1");
	wait_for_pump();
	shell("heater set 37");
	shell("pump move 5000 500");
	client_bye();
	assert_heating(37000);
	zassert_equal(pump_now().activity, PUMP_MOVING);
	shell("pump stop");

	/* The program switched off, then the shell switched on. */
	CALL("heater.set", "target=37");
	CALL("heater.off", "");
	shell("heater set 45");
	client_open();
	assert_heating(45000);
}

ZTEST(rpc, test_shell_and_program)
{
	uint32_t command;

	shell("pump move 5000 500");
	REFUSED(RPC_ERROR_BUSY, "pump.move", "volume=1");
	CALL("pump.status", "");
	assert_text("activity", "moving");
	CALL("pump.stop", "");
	zassert_equal(pump_now().activity, PUMP_IDLE);

	CALL("pump.move", "volume=1 rate=0.5");
	command = (uint32_t)result_number("command");
	shell("pump stop");
	CALL("pump.result", "command=%u", command);
	assert_text("result", "stopped");

	CALL("heater.set", "target=60");
	shell("heater off");
	CALL("heater.status", "");
	zassert_false(result_bool("on"));
}

/* ---- Claims and scripts ---- */

/* As the claim of a script: it blocks all methods that control. */
RPC_CLAIM_ALL_DEFINE(test_claim);

ZTEST(rpc, test_claim)
{
	CALL("heater.set", "target=60");
	rpc_claim_take(&test_claim, "script assay, run %u", 12);
	REFUSED(RPC_ERROR_BUSY, "heater.set", "target=37");
	zassert_str_equal(error_reason(), "script assay, run 12");
	REFUSED(RPC_ERROR_BUSY, "heater.off", "");
	REFUSED(RPC_ERROR_BUSY, "pump.home", "");
	REFUSED(RPC_ERROR_BUSY, "pump.move", "volume=1");
	REFUSED(RPC_ERROR_BUSY, "pump.stop", "");
	REFUSED(RPC_ERROR_BUSY, "measure.start", "duration=1");
	REFUSED(RPC_ERROR_BUSY, "measure.stop", "");
	CALL("heater.status", "");
	CALL("pump.status", "");
	CALL("pump.result", "command=1");
	CALL("measure.status", "");
	CALL("measure.value", "channel=\"fluid\"");
	CALL("measure.channel", "index=1");
	/* A claim without a script delays nothing. */
	client_open();
	assert_heater_off();
	rpc_claim_release(&test_claim);
}

/* The script can use the heater of the program. Thus, it goes off after it. */
ZTEST(rpc, test_gone_during_a_script)
{
	ARRAY_FOR_EACH(ways, i) {
		/* The wait for the script can be longer than a session. */
		client_open();
		CALL("heater.set", "target=60");
		start_script("sleep(40)");
		k_msleep(500);
		ways[i]();
		if (script_running() != NULL) {
			assert_heating(60000);
			end_script(SCRIPT_DONE);
		}
		assert_heater_off();
	}
}

ZTEST(rpc, test_the_script_takes_over)
{
	CALL("heater.set", "target=60");
	start_script("sleep(2) heater.set(50) sleep(1)");
	k_msleep(500);
	client_open();
	end_script(SCRIPT_DONE);
	/* After a normal end, the script decides what stays on. */
	assert_heating(50000);
}

/* During a script, the program only asks. Also a new one. */
ZTEST(rpc, test_busy_during_a_script)
{
	CALL("heater.set", "target=60");
	start_script("sleep(3)");
	k_msleep(500);
	client_open();
	REFUSED(RPC_ERROR_BUSY, "heater.set", "target=55");
	zassert_true(strncmp(error_reason(), "script t, run ", 14) == 0, "%s", error_reason());
	REFUSED(RPC_ERROR_BUSY, "heater.off", "");
	REFUSED(RPC_ERROR_BUSY, "pump.move", "volume=1");
	REFUSED(RPC_ERROR_BUSY, "pump.stop", "");
	REFUSED(RPC_ERROR_BUSY, "measure.start", "duration=1");
	CALL("heater.status", "");
	assert_text("fault", "none");
	CALL("pump.status", "");
	CALL("measure.status", "");
	end_script(SCRIPT_DONE);
	assert_heater_off();
	CALL("pump.move", "volume=0.1");
}

ZTEST(rpc, test_shell_setting_stays_after_a_script)
{
	CALL("heater.set", "target=60");
	start_script("sleep(3)");
	k_msleep(500);
	client_open();
	shell("heater set 40");
	end_script(SCRIPT_DONE);
	assert_heating(40000);
}

/* A movement of the program is not one of the script: it stops at once. */
ZTEST(rpc, test_pump_stops_during_a_script)
{
	CALL("pump.move", "volume=10 rate=0.5");
	start_script("sleep(3)");
	k_msleep(500);
	client_open();
	zassert_equal(pump_now().activity, PUMP_IDLE);
	zassert_not_null(script_running());
	end_script(SCRIPT_DONE);
}

/* ---- Scripts that the program starts, with values ---- */

static uint32_t start_run(const char *name, const char *values)
{
	k_sem_reset(&ended);
	CALL("script.start", "name=\"%s\" values={%s}", name, values);

	return (uint32_t)result_number("run");
}

/* Wait for the end, and keep the session alive. */
static void expect_result(uint32_t run, const char *expected)
{
	for (int i = 0; i < 600 && k_sem_take(&ended, K_SECONDS(1)) != 0; i++) {
		CALL("script.status", "");
	}
	CALL("script.result", "run=%u", run);
	zassert_str_equal(result_text("result"), expected, "%s: %s", result_text("result"),
			  result_is_null("error") ? "" : result_text("error"));
}

ZTEST(rpc, test_scripts_with_values)
{
	volume_of_run = 0;
	expect_result(start_run("assay", "volume=2 incubate=1 warm=40"), "done");
	zassert_within(volume_of_run, 2.0, 0.001);
	assert_heater_off();

	heater_plant_set_temperature(20000);
	expect_result(start_run("full_assay", "volume=8 rate=1.5 record=1"), "done");
	zassert_within(volume_of_run, 8.0, 0.001);
	zassert_equal(pump_now().volume_ul, 0);

	expect_result(start_run("assay", "volume=20"), "refused");
	expect_result(start_run("full_assay", "speed=1"), "refused");
}

ZTEST(rpc, test_gone_during_its_script)
{
	uint32_t run;
	struct measure_state state;

	CALL("heater.set", "target=60");
	run = start_run("full_assay", "record=60");
	/* The recording */
	for (int i = 0; i < 300; i++) {
		measure_get(&state);
		if (state.activity == MEASURE_RECORDING) {
			break;
		}
		k_msleep(100);
		CALL("script.status", "");
	}
	if (state.activity != MEASURE_RECORDING) {
		client_open();
		CALL("script.result", "run=%u", run);
		zassert_unreachable("%s: %s", result_text("result"),
				    result_is_null("error") ? "" : result_text("error"));
	}
	client_open();
	end_script(SCRIPT_STOPPED);
	assert_heater_off();
	zassert_equal(pump_now().activity, PUMP_IDLE);
	measure_get(&state);
	zassert_equal(state.activity, MEASURE_IDLE);
	CALL("script.result", "run=%u", run);
	assert_text("result", "stopped");

	/* While the pump moves */
	(void)start_run("assay", "volume=10");
	k_msleep(2000);
	client_bye();
	end_script(SCRIPT_STOPPED);
	assert_heater_off();
	zassert_equal(pump_now().activity, PUMP_IDLE);
}

/* A number that the device never gave: not the same as one that it forgot. */
ZTEST(rpc, test_numbers_above_the_last_one)
{
	REFUSED(RPC_ERROR_NOT_FOUND, "pump.result", "command=%u", UINT32_MAX);
	REFUSED(RPC_ERROR_NOT_FOUND, "measure.result", "recording=%u", UINT32_MAX);
}

/* Times are in seconds, as everywhere. */
ZTEST(rpc, test_fluid_time)
{
	double before_s;

	tube_insert(100);
	zassert_ok(pump_move(1000, pump_max_rate(), NULL));
	wait_for_pump();
	before_s = k_uptime_get() / 1000.0;
	zassert_ok(pump_move(-1000, pump_max_rate(), NULL));
	wait_for_pump();
	CALL("measure.status", "");
	zassert_true(result_bool("fluid"));
	zassert_between_inclusive(result_number("fluid_time"), before_s, k_uptime_get() / 1000.0);
}

static void discard(const char *text)
{
	ARG_UNUSED(text);
}

/*
 * A prompt can stay open for days and uses no heat by itself. So the heater of a
 * program that is gone goes off at once, not when the prompt ends.
 */
ZTEST(rpc, test_gone_with_an_open_prompt)
{
	/* At the open prompt, and while the prompt still starts */
	const k_timeout_t times[] = {K_MSEC(500), K_NO_WAIT};

	ARRAY_FOR_EACH(times, t) {
		ARRAY_FOR_EACH(ways, i) {
			client_open();
			CALL("heater.set", "target=60");
			k_sem_reset(&ended);
			zassert_ok(script_repl_start(script_find("assay"), discard));
			k_sleep(times[t]);
			ways[i]();
			k_msleep(500);
			assert_heater_off();
			zassert_not_null(script_running(), "the prompt ended");
			zassert_ok(script_stop());
			zassert_ok(k_sem_take(&ended, K_SECONDS(10)));
		}
	}
}
