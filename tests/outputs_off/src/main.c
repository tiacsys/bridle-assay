/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The rule of the application for scripts that did not end as they should:
 * app/src/outputs_off.c. Each test looks at the emulated hardware.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/stepper/stepper_ctrl.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/ztest.h>

#include <bridle/script/script.h>

#include <bridle_assay/heater.h>
#include <bridle_assay/heater_plant.h>
#include <bridle_assay/pump.h>
#include <bridle_assay/syringe.h>
#include <bridle_assay/tube.h>

#include "app_test.h"

/* The module that the application declares. */
LOG_MODULE_REGISTER(bridle_assay, CONFIG_BRIDLE_ASSAY_LOG_LEVEL);

/* Heat, then give the control thread time to switch the element on. */
#define HEAT    "heater.set(60) sleep(0.5)\n"
#define FOREVER "sleep(100)"

static K_SEM_DEFINE(ended, 0, 1);
static enum script_result result;
static char message[CONFIG_SCRIPT_MESSAGE_SIZE];

static void on_ended(const struct script_report *report)
{
	result = report->result;
	strncpy(message, report->message, sizeof(message) - 1);
	k_sem_give(&ended);
}

static K_SEM_DEFINE(ready, 0, 1);
/* What the emulated syringe held when the assay said so. */
static int32_t filled_ul;
static int32_t added_ul;
uint32_t content_at_detection;
/* When the script printed these lines, in ms */
static int64_t go_ms;
static int64_t added_ms;
static int64_t incubated_ms;
/* The lines with a warning */
static int warnings;
/* Somebody else moves this volume when the assay prints a line with this start. */
static const char *foreign_at;
static int32_t foreign_ul;

static void on_output(const struct script *script, const char *line)
{
	ARG_UNUSED(script);

	if (foreign_at != NULL && strncmp(line, foreign_at, strlen(foreign_at)) == 0) {
		(void)pump_move(foreign_ul, pump_max_rate(), NULL);
	}
	if (strstr(line, "warning:") != NULL) {
		warnings++;
	}
	if (strcmp(line, "go") == 0) {
		go_ms = k_uptime_get();
		k_sem_give(&ready);
	} else if (strcmp(line, "incubated") == 0) {
		incubated_ms = k_uptime_get();
	} else if (strncmp(line, "filled:", 7) == 0) {
		filled_ul = syringe_get_volume();
	} else if (strncmp(line, "added:", 6) == 0) {
		added_ms = k_uptime_get();
		added_ul = syringe_get_volume();
	} else if (strcmp(line, "fluid detected") == 0) {
		content_at_detection = tube_content();
	}
}

/* The name sorts after the listener of the application. */
SCRIPT_LISTENER_DEFINE(test_ended, on_output, on_ended);

static void start(const char *text)
{
	static struct script script = {.name = "t"};

	script.text = text;
	script.size = strlen(text);
	k_sem_reset(&ended);
	zassert_ok(script_start(&script));
}

static void expect_end(enum script_result expected)
{
	zassert_ok(k_sem_take(&ended, K_SECONDS(10)), "the script does not end");
	zassert_equal(result, expected, "%s", script_result_name(result));
}

void run_script(const char *text, enum script_result expected)
{
	start(text);
	zassert_ok(k_sem_take(&ended, K_SECONDS(120)), "the script does not end");
	zassert_equal(result, expected, "%s: %s", script_result_name(result), message);
}

void expect_message(const char *expected)
{
	zassert_not_null(strstr(message, expected), "message: %s", message);
}

static void assert_no_power(void)
{
	int32_t before = heater_plant_get_temperature();

	zassert_false(heater_plant_element_is_on(), "the element has power");
	k_msleep(1000);
	zassert_false(heater_plant_element_is_on(), "the element has power again");
	zassert_true(heater_plant_get_temperature() < before, "it does not cool down");
}

/* The script heats until the test lets it end. */
static void start_and_heat(const char *text)
{
	start(text);
	k_msleep(300);
	zassert_true(heater_plant_element_is_on(), "the script does not heat");
}

static enum pump_activity activity(void)
{
	struct pump_state state;

	pump_get(&state);

	return state.activity;
}

void wait_for_pump(void)
{
	while (activity() != PUMP_IDLE) {
		k_msleep(10);
	}
}

/* The pump knows its position after this, and the syringe is empty. */
static void home(void)
{
	zassert_ok(pump_home(NULL));
	wait_for_pump();
}

/* The motor stands: the emulated plunger does not move any more. */
static void assert_pump_stands(void)
{
	int32_t steps = syringe_get_steps();

	k_msleep(500);
	zassert_equal(syringe_get_steps(), steps, "the motor runs");
}

static bool pin_broken;
static bool stop_broken;

/* Take the place of the drivers in the heater and the pump. */
int test_pin_set_dt(const struct gpio_dt_spec *spec, int value)
{
	return pin_broken ? -EIO : gpio_pin_set_dt(spec, value);
}

int test_stepper_stop(const struct device *dev)
{
	return stop_broken ? -EIO : stepper_ctrl_stop(dev);
}

void reset_hardware(void)
{
	if (script_abort() == 0) {
		(void)k_sem_take(&ended, K_SECONDS(10));
	}
	pin_broken = false;
	stop_broken = false;
	heater_off();
	pump_stop();
	home();
	heater_plant_set_temperature(20000);
	k_msleep(250);
}

static void before(void *fixture)
{
	ARG_UNUSED(fixture);

	reset_hardware();
	warnings = 0;
}

ZTEST_SUITE(outputs_off, NULL, NULL, before, NULL, NULL);

ZTEST(outputs_off, test_error_in_setup)
{
	start("function setup() " HEAT " error('x') end\nfunction main() end");
	expect_end(SCRIPT_FAILED);
	assert_no_power();
}

ZTEST(outputs_off, test_error_in_main)
{
	start("function main() " HEAT " error('x') end");
	expect_end(SCRIPT_FAILED);
	assert_no_power();
}

ZTEST(outputs_off, test_error_in_teardown)
{
	start("function main() end\nfunction teardown() " HEAT " error('x') end");
	expect_end(SCRIPT_FAILED);
	assert_no_power();
}

ZTEST(outputs_off, test_error_outside_of_functions)
{
	start(HEAT "error('x')");
	expect_end(SCRIPT_FAILED);
	assert_no_power();
}

ZTEST(outputs_off, test_stop_without_teardown)
{
	start_and_heat("function main() heater.set(60) " FOREVER " end");
	zassert_ok(script_stop());
	expect_end(SCRIPT_STOPPED);
	assert_no_power();
}

ZTEST(outputs_off, test_abort)
{
	start_and_heat("function main() heater.set(60) " FOREVER " end\n"
		       "function teardown() heater.off() end");
	zassert_ok(script_abort());
	expect_end(SCRIPT_ABORTED);
	assert_no_power();
}

ZTEST(outputs_off, test_abort_in_teardown)
{
	start_and_heat("function main() end\n"
		       "function teardown() heater.set(60) " FOREVER " end");
	zassert_ok(script_abort());
	expect_end(SCRIPT_ABORTED);
	assert_no_power();
}

ZTEST(outputs_off, test_teardown_takes_too_long)
{
	start_and_heat("function main() end\n"
		       "function teardown() heater.set(60) " FOREVER " end");
	expect_end(SCRIPT_ABORTED);
	assert_no_power();
}

ZTEST(outputs_off, test_after_a_normal_end_the_script_decides)
{
	start("function main() " HEAT " end");
	expect_end(SCRIPT_DONE);
	k_msleep(500);
	zassert_true(heater_plant_element_is_on());
}

static void write_console(const char *text)
{
	ARG_UNUSED(text);
}

/* Also without a heater message during the prompt. */
ZTEST(outputs_off, test_after_a_prompt_the_heater_is_off)
{
	zassert_ok(heater_set(60000));
	k_msleep(300);
	zassert_ok(script_repl_start(NULL, write_console));
	script_repl_input((const uint8_t *)"\x04", 1);
	expect_end(SCRIPT_DONE);
	assert_no_power();
}

/* main() left the heater on, then the end comes during teardown(). */
ZTEST(outputs_off, test_stop_during_teardown)
{
	start_and_heat("function main() heater.set(60) end\n"
		       "function teardown() sleep(0.5) end");
	zassert_ok(script_stop());
	expect_end(SCRIPT_STOPPED);
	assert_no_power();
}

ZTEST(outputs_off, test_abort_during_teardown_after_main)
{
	start_and_heat("function main() heater.set(60) end\n"
		       "function teardown() sleep(0.5) end");
	zassert_ok(script_abort());
	expect_end(SCRIPT_ABORTED);
	assert_no_power();
}

/* The prompt option alone, or an earlier prompt, does not change the rule. */
ZTEST(outputs_off, test_after_a_prompt_a_script_decides_again)
{
	zassert_ok(script_repl_start(NULL, write_console));
	k_msleep(100);
	script_repl_input((const uint8_t *)"\x04", 1);
	expect_end(SCRIPT_DONE);

	start("function main() " HEAT " end");
	expect_end(SCRIPT_DONE);
	k_msleep(500);
	zassert_true(heater_plant_element_is_on());
}

/* The report of an old script does not switch off a later command. */
ZTEST(outputs_off, test_command_after_a_failed_script)
{
	start("function main() " HEAT " error('x') end");
	expect_end(SCRIPT_FAILED);
	zassert_ok(heater_set(60000));
	k_msleep(1000);
	zassert_true(heater_plant_element_is_on());
}

/* A movement of 2.5 s at the highest rate, and the end comes after 0.5 s. */
#define PUMPING "pump.move(5) sleep(0.5)\n"

ZTEST(outputs_off, test_error_stops_the_pump)
{
	start("function main() " PUMPING " error('x') end");
	expect_end(SCRIPT_FAILED);
	assert_pump_stands();
	zassert_true(syringe_get_volume() < 4000, "%d", syringe_get_volume());
}

ZTEST(outputs_off, test_abort_stops_the_pump)
{
	start("function main() " PUMPING FOREVER " end");
	k_msleep(500);
	zassert_ok(script_abort());
	expect_end(SCRIPT_ABORTED);
	assert_pump_stands();
}

ZTEST(outputs_off, test_prompt_stops_the_pump)
{
	zassert_ok(pump_move(5000, pump_max_rate(), NULL));
	zassert_ok(script_repl_start(NULL, write_console));
	script_repl_input((const uint8_t *)"\x04", 1);
	expect_end(SCRIPT_DONE);
	assert_pump_stands();
}

ZTEST(outputs_off, test_after_a_normal_end_the_pump_continues)
{
	start("function main() " PUMPING " end");
	expect_end(SCRIPT_DONE);
	while (activity() != PUMP_IDLE) {
		k_msleep(10);
	}
	zassert_equal(syringe_get_volume(), 5000);
}

ZTEST(outputs_off, test_pump_command_after_a_failed_script)
{
	start("error('x')");
	expect_end(SCRIPT_FAILED);
	zassert_ok(pump_move(1000, pump_max_rate(), NULL));
	k_msleep(1000);
	zassert_equal(syringe_get_volume(), 1000);
}

ZTEST(outputs_off, test_a_pump_that_does_not_stop_does_not_keep_the_heater_on)
{
	start_and_heat("function main() heater.set(60) pump.move(5) " FOREVER " end");
	stop_broken = true;
	zassert_ok(script_abort());
	expect_end(SCRIPT_ABORTED);
	assert_no_power();
}

ZTEST(outputs_off, test_a_heater_that_does_not_switch_off_does_not_keep_the_pump_on)
{
	start_and_heat("function main() heater.set(60) pump.move(5) " FOREVER " end");
	pin_broken = true;
	zassert_ok(script_abort());
	expect_end(SCRIPT_ABORTED);
	assert_pump_stands();
}

/* The assay with a main() of the test. Its setup() and teardown() stay. */
static void start_assay_with(const char *more)
{
	static char text[4096];
	const struct script *assay = script_find("assay");

	zassert_not_null(assay);
	zassert_true(assay->size + strlen(more) < sizeof(text));
	memcpy(text, assay->text, assay->size);
	strcpy(&text[assay->size], more);
	start(text);
}

static void run_assay(const char *at, int32_t foreign, enum script_result expected)
{
	filled_ul = -1;
	added_ul = -1;
	foreign_at = at;
	foreign_ul = foreign;
	k_sem_reset(&ended);
	zassert_ok(script_start(script_find("assay")));
	zassert_ok(k_sem_take(&ended, K_SECONDS(120)), "the assay does not end");
	foreign_at = NULL;
	zassert_equal(result, expected, "%s", message);
}

ZTEST(outputs_off, test_the_assay_moves_the_liquid)
{
	run_assay(NULL, 0, SCRIPT_DONE);
	zassert_equal(filled_ul, 5000, "%d", filled_ul);
	zassert_equal(added_ul, 0, "%d", added_ul);
	zassert_equal(warnings, 0);
}

/* Run the assay with this main(), and return the time from "go" to "incubated". */
static int64_t time_of_incubation(const char *main_function)
{
	go_ms = 0;
	incubated_ms = 0;
	start_assay_with(main_function);
	zassert_ok(k_sem_take(&ended, K_SECONDS(120)), "the assay does not end");
	zassert_equal(result, SCRIPT_DONE, "%s", message);
	zassert_equal(warnings, 0);

	return incubated_ms - go_ms;
}

/* The incubation is 10 s. It counts from the start of the pump, not from its end. */
ZTEST(outputs_off, test_the_assay_incubates_from_the_start_of_the_pump)
{
	int64_t time = time_of_incubation("function main() heat() fill() warm_up() print('go')\n"
					  "add_liquid() incubate() print('incubated') end");

	zassert_true(added_ms - go_ms > 2000, "the pump took %lld ms", added_ms - go_ms);
	zassert_within(time, 10000, 200, "%lld ms", time);

	/* Alone, as at the prompt: the full time. */
	time = time_of_incubation("function main() print('go') incubate() print('incubated') end");
	zassert_within(time, 10000, 200, "%lld ms", time);
}

/* Somebody else changes the volume: the assay must not add a wrong one. */
ZTEST(outputs_off, test_the_assay_refuses_a_wrong_volume)
{
	run_assay("filled:", 1000, SCRIPT_FAILED);
	zassert_not_null(strstr(message, "holds 6.0 ml, not 5"), "%s", message);
	zassert_equal(syringe_get_volume(), 6000, "the assay moved a wrong volume");
	before(NULL);
	run_assay("filled:", -1000, SCRIPT_FAILED);
	zassert_not_null(strstr(message, "holds 4.0 ml, not 5"), "%s", message);
}

/* Somebody else draws the liquid back out of the sample. */
ZTEST(outputs_off, test_the_assay_refuses_liquid_that_came_back)
{
	run_assay("added:", 5000, SCRIPT_FAILED);
	zassert_not_null(strstr(message, "holds 5.0 ml, not 0"), "%s", message);
}

/* Each step of the assay, and what it needs before. */
static const struct step {
	const char *before;
	const char *step;
	bool pumps;
} steps[] = {
	{"", "heat() sleep(100)", false},
	{"heat()", "fill()", true},
	{"heat()", "warm_up()", false},
	{"heat() fill()", "add_liquid()", true},
	{"heat()", "incubate()", false}, /* Nothing to cool down without warming up. */
	{"heat() warm_up()", "cool_down()", false},
};

enum end {
	END_STOP,
	END_ABORT,
	END_ERROR,
};

enum broken {
	BROKEN_NONE,
	BROKEN_HEATER,
	BROKEN_PUMP,
};

static void end_in_step(const struct step *step, enum end end, enum broken broken,
			enum script_result expected)
{
	char more[200];

	before(NULL);
	snprintf(more, sizeof(more), "function main() %s print('go') %s %s end", step->before,
		 end == END_ERROR ? "spawn(function() sleep(0.5) error('x') end)" : "", step->step);
	k_sem_reset(&ready);
	start_assay_with(more);
	zassert_ok(k_sem_take(&ready, K_SECONDS(60)), "%s: not reached", step->step);
	k_msleep(300);
	if (step->pumps) {
		zassert_not_equal(activity(), PUMP_IDLE, "%s: the pump stands", step->step);
	}
	pin_broken = broken == BROKEN_HEATER;
	stop_broken = broken == BROKEN_PUMP;
	if (end == END_STOP) {
		zassert_ok(script_stop(), "%s", step->step);
	} else if (end == END_ABORT) {
		zassert_ok(script_abort(), "%s", step->step);
	}
	zassert_ok(k_sem_take(&ended, K_SECONDS(10)), "%s", step->step);

	/* A broken driver can turn a stop into a failure, but never into "done". */
	if (broken == BROKEN_NONE) {
		zassert_equal(result, expected, "%s: %s %s", step->step, script_result_name(result),
			      message);
	} else {
		zassert_not_equal(result, SCRIPT_DONE, "%s", step->step);
	}
	if (broken != BROKEN_HEATER) {
		assert_no_power();
	}
	if (broken != BROKEN_PUMP) {
		assert_pump_stands();
	}
}

/*
 * A stop, an abort and an error during each step, also with one driver broken at
 * that moment. The other output must still be off.
 */
ZTEST(outputs_off, test_each_end_in_each_step_of_the_assay)
{
	static const enum script_result expected[] = {SCRIPT_STOPPED, SCRIPT_ABORTED,
						      SCRIPT_FAILED};

	ARRAY_FOR_EACH_PTR(steps, step) {
		for (enum end end = END_STOP; end <= END_ERROR; end++) {
			for (enum broken broken = BROKEN_NONE; broken <= BROKEN_PUMP; broken++) {
				end_in_step(step, end, broken, expected[end]);
			}
		}
	}
}
