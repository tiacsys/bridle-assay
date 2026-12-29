/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdlib.h>
#include <string.h>

#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/shell/shell_dummy.h>
#include <zephyr/ztest.h>

#include <bridle/script/lua.h>
#include <bridle/script/script.h>

#include <bridle_assay/heater.h>
#include <bridle_assay/heater_plant.h>

#include "script_test.h"

#define PERIOD CONFIG_BRIDLE_ASSAY_HEATER_PERIOD_MS
#define ROOM   20000

static K_SEM_DEFINE(ended, 0, 1);
static enum script_result result;
static char message[CONFIG_SCRIPT_MESSAGE_SIZE];
char output[64];

static void on_output(const struct script *script, const char *line)
{
	ARG_UNUSED(script);

	strncpy(output, line, sizeof(output) - 1);
}

static void on_ended(const struct script_report *report)
{
	result = report->result;
	strncpy(message, report->message, sizeof(message) - 1);
	k_sem_give(&ended);
}

SCRIPT_LISTENER_DEFINE(test_script_listener, on_output, on_ended);

/* Simulated time does not pass on native_sim while Lua calculates. */
static int l_spin(lua_State *L)
{
	ARG_UNUSED(L);

	k_busy_wait(100);

	return 0;
}

static bool pin_broken;

/* Takes the place of gpio_pin_set_dt() in the heater. */
int test_pin_set_dt(const struct gpio_dt_spec *spec, int value)
{
	return pin_broken ? -EIO : gpio_pin_set_dt(spec, value);
}

static int l_break_pin(lua_State *L)
{
	ARG_UNUSED(L);

	pin_broken = true;

	return 0;
}

/* While the scheduler is locked, the control thread cannot run. */
static int l_lock(lua_State *L)
{
	ARG_UNUSED(L);

	k_sched_lock();

	return 0;
}

static int l_unlock(lua_State *L)
{
	ARG_UNUSED(L);

	k_sched_unlock();

	return 0;
}

static const luaL_Reg test_funcs[] = {
	{"break_pin", l_break_pin},
	{"lock", l_lock},
	{"spin", l_spin},
	{"unlock", l_unlock},
	{NULL, NULL},
};

SCRIPT_LUA_LIB_DEFINE(test, test_funcs);

static int messages;
static K_SEM_DEFINE(unblock, 0, 1);

static enum {
	LISTEN,
	BLOCK,
	SPIN,
} listener_action;

/* Runs after the listener of the script binding. */
static void on_state(const struct zbus_channel *chan)
{
	ARG_UNUSED(chan);

	messages++;
	if (listener_action == BLOCK) {
		(void)k_sem_take(&unblock, K_FOREVER);
	}
	while (listener_action == SPIN) {
		k_busy_wait(100);
	}
}

ZBUS_LISTENER_DEFINE(test_listener, on_state);
ZBUS_CHAN_ADD_OBS(heater_chan, test_listener, 1);

static struct heater_state get(void)
{
	struct heater_state s;

	heater_get(&s);

	return s;
}

void start(const char *text)
{
	static struct script script = {.name = "t"};

	script.text = text;
	script.size = strlen(text);
	message[0] = '\0';
	output[0] = '\0';
	k_sem_reset(&ended);
	zassert_ok(script_start(&script));
}

void expect_end(enum script_result expected, int32_t timeout_ms)
{
	zassert_ok(k_sem_take(&ended, K_MSEC(timeout_ms)), "the script does not end");
	zassert_equal(result, expected, "%s: %s", script_result_name(result), message);
}

void expect_error(const char *text, const char *expected)
{
	start(text);
	expect_end(SCRIPT_FAILED, 2000);
	zassert_not_null(strstr(message, expected), "message: %s", message);
}

void abort_script(void)
{
	if (script_abort() == 0) {
		(void)k_sem_take(&ended, K_SECONDS(2));
	}
}

static void before(void *fixture)
{
	ARG_UNUSED(fixture);

	pin_broken = false;
	listener_action = LISTEN;
	k_sem_give(&unblock);
	abort_script();
	heater_off();
	heater_plant_fail_sensor(false);
	heater_plant_set_temperature(ROOM);
	k_msleep(2 * PERIOD + PERIOD / 2);
	k_sem_reset(&unblock);
}

ZTEST_SUITE(heater_script, NULL, NULL, before, NULL, NULL);

ZTEST(heater_script, test_the_script_of_the_issue)
{
	start("heater.set(37)\n"
	      "wait_until(heater.reached, { timeout = 60 })\n"
	      "print(heater.temperature())\n"
	      "heater.off()\n");
	expect_end(SCRIPT_DONE, 70000);

	float temperature = strtof(output, NULL);

	zassert_true(temperature > 36.4f && temperature < 37.6f, "output: %s", output);
	zassert_false(get().on);
}

ZTEST(heater_script, test_extra_arguments_are_refused)
{
	expect_error("heater.set(37, 1)", "bad argument #2 to 'set' (too many arguments)");
	expect_error("heater.off(1)", "too many arguments");
	expect_error("heater.reached(true)", "too many arguments");
	expect_error("heater.temperature(1)", "too many arguments");
	zassert_false(get().on);
}

ZTEST(heater_script, test_targets_in_degrees_celsius)
{
	start("heater.set(37.5)");
	expect_end(SCRIPT_DONE, 2000);
	zassert_equal(get().target_mc, 37500);
	zassert_true(get().on, "the heater stays on after the script");
}

ZTEST(heater_script, test_refused_targets_give_the_line)
{
	expect_error("heater.set(37)\nheater.set(120)\n",
		     "t:2: the target must be from 25.0 to 94.5 C");
	zassert_equal(get().target_mc, 37000);
	expect_error("heater.set(24.9)", "t:1: the target must be from");
	expect_error("heater.set(1e30)", "t:1: the target must be from");
	expect_error("heater.set(-1e30)", "t:1: the target must be from");
	expect_error("heater.set(0/0)", "t:1: the target must be from");
	expect_error("heater.set('warm')", "t:1: bad argument #1");
}

ZTEST(heater_script, test_off_reports_a_failed_gpio)
{
	expect_error("heater.set(37)\ntest.break_pin()\nheater.off()",
		     "t:3: heater: cannot switch off (error -5)");
}

ZTEST(heater_script, test_shell_off_reports_a_failed_gpio)
{
	const struct shell *sh = shell_backend_dummy_get_ptr();

	WAIT_FOR(shell_ready(sh), 1000000, k_msleep(10));
	zassert_ok(heater_set(37000));
	pin_broken = true;
	zassert_equal(shell_execute_cmd(sh, "heater off"), -EIO);
}

/*
 * The control thread usually runs inside each call of heater.set() from a
 * script. Every second time, it cannot run before the question.
 */
ZTEST(heater_script, test_reached_refers_to_the_new_target)
{
	start("heater.set(37)\n"
	      "wait_until(heater.reached, { timeout = 60 })\n"
	      "local checked = 0\n"
	      "for i = 1, 5000 do\n"
	      "  if i % 2 == 0 then test.lock() end\n"
	      "  heater.set(60)\n"
	      "  assert(not heater.reached(), i)\n"
	      "  if i % 2 == 0 then test.unlock() end\n"
	      "  if i % 7 == 0 then sleep(0.001) end\n"
	      "  heater.set(37)\n"
	      "  local near = math.abs(heater.temperature() - 37) < 0.4\n"
	      "  local reached = heater.reached()\n"
	      "  if near and math.abs(heater.temperature() - 37) < 0.4 then\n"
	      "    assert(reached, i)\n"
	      "    checked = checked + 1\n"
	      "  end\n"
	      "  if i % 11 == 0 then sleep(0.001) end\n"
	      "  if not near then sleep(0.1) end\n"
	      "end\n"
	      "print(checked)\n");
	expect_end(SCRIPT_DONE, 600000);
	zassert_true(atoi(output) > 2000, "only %s checks", output);
}

ZTEST(heater_script, test_sensor_failure_ends_the_wait)
{
	start("heater.set(60)\nwait_until(heater.reached)\n");
	k_msleep(500);
	heater_plant_fail_sensor(true);
	expect_end(SCRIPT_FAILED, 1000);
	zassert_not_null(strstr(message, "t:2: "), "message: %s", message);
	zassert_not_null(strstr(message, "heater: sensor failure"), "message: %s", message);
	expect_error("print(heater.temperature())", "heater: sensor failure");
	expect_error("heater.set(37)", "heater: sensor failure");
	start("heater.off()");
	expect_end(SCRIPT_DONE, 1000);
}

/* Keeps the engine and the publisher away from the CPU. */
static void hog(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	while (true) {
		k_busy_wait(100);
	}
}

static K_THREAD_STACK_DEFINE(other_stack, 1024);
static struct k_thread other_thread;

static k_tid_t start_thread(k_thread_entry_t entry, int priority)
{
	return k_thread_create(&other_thread, other_stack, K_THREAD_STACK_SIZEOF(other_stack),
			       entry, NULL, NULL, NULL, priority, 0, K_NO_WAIT);
}

/* The sensor works again before the script looks at the heater. */
ZTEST(heater_script, test_short_sensor_failure_ends_the_wait)
{
	k_tid_t thread;

	start("heater.set(60)\nwait_until(heater.reached, { timeout = 30 })\n");
	k_msleep(500);
	thread = start_thread(hog, K_PRIO_PREEMPT(1));
	heater_plant_fail_sensor(true);
	k_msleep(2 * PERIOD);
	heater_plant_fail_sensor(false);
	k_msleep(2 * PERIOD);
	zassert_equal(get().fault, HEATER_FAULT_NONE);
	k_thread_abort(thread);
	expect_end(SCRIPT_FAILED, 1000);
	zassert_not_null(strstr(message, "heater: off after sensor failure"), "message: %s",
			 message);
}

ZTEST(heater_script, test_pcall_catches_a_heater_error)
{
	heater_plant_fail_sensor(true);
	k_msleep(2 * PERIOD);
	start("print(pcall(wait_until, heater.reached))");
	expect_end(SCRIPT_DONE, 1000);
	zassert_not_null(strstr(output, "false"), "output: %s", output);
}

ZTEST(heater_script, test_abort_leaves_the_heater_on)
{
	start("function teardown() heater.off() end\n"
	      "function main() heater.set(37) sleep(100) end\n");
	k_msleep(500);
	zassert_ok(script_abort());
	expect_end(SCRIPT_ABORTED, 1000);
	zassert_true(get().on);

	start("function teardown() heater.off() end\n"
	      "function main() heater.set(37) sleep(100) end\n");
	k_msleep(500);
	zassert_ok(script_stop());
	expect_end(SCRIPT_STOPPED, 1000);
	zassert_false(get().on);
}

ZTEST(heater_script, test_script_that_hangs)
{
	int count;

	start("heater.set(37)\nwhile true do test.spin() end\n");
	k_msleep(1000);
	count = messages;
	k_msleep(20000);
	zassert_true(get().reached, "temperature %d", get().temperature_mc);
	zassert_true(messages > count, "the publisher does not run");
	zassert_ok(script_abort());
	expect_end(SCRIPT_ABORTED, 1000);
}

ZTEST(heater_script, test_listener_that_blocks)
{
	listener_action = BLOCK;
	start("heater.set(37)\nwait_until(heater.reached, { timeout = 60 })\n");
	expect_end(SCRIPT_DONE, 70000);
	zassert_true(get().reached);
}

static int runs;

/* Stands for the shell: the priority that the heater gives it. */
static void like_the_shell(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	while (true) {
		k_msleep(10);
		runs++;
	}
}

ZTEST(heater_script, test_listener_that_spins)
{
	k_tid_t shell = start_thread(like_the_shell, 12);
	int count;

	listener_action = SPIN;
	start("heater.set(37)\nsleep(100)\n");
	k_msleep(100);
	runs = 0;
	k_msleep(20000);
	count = runs;
	listener_action = LISTEN;
	k_thread_abort(shell);

	zassert_true(count > 100, "the thread ran %d times", count);
	zassert_true(get().reached, "the control loop stopped");
}
