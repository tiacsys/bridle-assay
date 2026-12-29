/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The rule of the application for scripts that did not end as they should:
 * app/src/outputs_off.c. Each test looks at the emulated hardware.
 */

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

/* The module that the application declares. */
LOG_MODULE_REGISTER(bridle_assay, CONFIG_BRIDLE_ASSAY_LOG_LEVEL);

/* Heat, then give the control thread time to switch the element on. */
#define HEAT    "heater.set(60) sleep(0.5)\n"
#define FOREVER "sleep(100)"

static K_SEM_DEFINE(ended, 0, 1);
static enum script_result result;

static void on_ended(const struct script_report *report)
{
	result = report->result;
	k_sem_give(&ended);
}

/* The name sorts after the listener of the application. */
SCRIPT_LISTENER_DEFINE(test_ended, NULL, on_ended);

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

/* The pump knows its position after this, and the syringe is empty. */
static void home(void)
{
	zassert_ok(pump_home(NULL));
	while (activity() != PUMP_IDLE) {
		k_msleep(10);
	}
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

static void before(void *fixture)
{
	ARG_UNUSED(fixture);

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
