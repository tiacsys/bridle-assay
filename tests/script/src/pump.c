/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdlib.h>
#include <string.h>

#include <zephyr/drivers/stepper/stepper_ctrl.h>
#include <zephyr/kernel.h>
#include <zephyr/shell/shell_dummy.h>
#include <zephyr/ztest.h>

#include <bridle/script/lua.h>

#include <bridle_assay/heater.h>
#include <bridle_assay/heater_plant.h>
#include <bridle_assay/pump.h>
#include <bridle_assay/syringe.h>

#include "script_test.h"

/* Home and wait, the start of most scripts. Line 1. */
#define HOME "pump.home() wait_until(pump.finished, {timeout = 60})\n"
#define WAIT "wait_until(pump.finished, {timeout = 60})\n"

/*
 * The table "other" uses the pump the way another thread does, for example the
 * shell: without the script binding.
 */
static int l_other_home(lua_State *L)
{
	ARG_UNUSED(L);

	(void)pump_home(NULL);

	return 0;
}

static int l_other_move(lua_State *L)
{
	(void)pump_move(luaL_checkinteger(L, 1), pump_max_rate(), NULL);

	return 0;
}

static int l_other_stop(lua_State *L)
{
	ARG_UNUSED(L);

	pump_stop();

	return 0;
}

static int l_other_idle(lua_State *L)
{
	struct pump_state state;

	pump_get(&state);
	lua_pushboolean(L, state.activity == PUMP_IDLE);

	return 1;
}

/* The full switch closes too early: the next move to more than 1 ml fails. */
static int l_other_break(lua_State *L)
{
	ARG_UNUSED(L);

	syringe_set_switches(-100, 1000);

	return 0;
}

static bool stop_broken;

/* Takes the place of stepper_ctrl_stop() in the pump. */
int test_stepper_stop(const struct device *dev)
{
	return stop_broken ? -EIO : stepper_ctrl_stop(dev);
}

static int l_other_break_stop(lua_State *L)
{
	ARG_UNUSED(L);

	stop_broken = true;

	return 0;
}

static const luaL_Reg other_funcs[] = {
	{"break_stop", l_other_break_stop},
	{"break_switch", l_other_break},
	{"home", l_other_home},
	{"idle", l_other_idle},
	{"move", l_other_move},
	{"stop", l_other_stop},
	{NULL, NULL},
};

SCRIPT_LUA_LIB_DEFINE(other, other_funcs);

static struct pump_state get(void)
{
	struct pump_state s;

	pump_get(&s);

	return s;
}

static void done(const char *text)
{
	start(text);
	expect_end(SCRIPT_DONE, 60000);
}

static void before(void *fixture)
{
	ARG_UNUSED(fixture);

	stop_broken = false;
	abort_script();
	pump_stop();
	heater_off();
	/*
	 * A constant temperature: then the heater reports nothing, and only the
	 * pump wakes a waiting script.
	 */
	heater_plant_set_temperature(20000);
	syringe_reset_switches();
	syringe_set_volume(3000);
	/* A homing with a known position does not search far. Search twice. */
	for (int i = 0; i < 2; i++) {
		zassert_ok(pump_home(NULL));
		while (get().activity != PUMP_IDLE) {
			k_msleep(10);
		}
		if (get().fault == PUMP_FAULT_NONE) {
			break;
		}
	}
	zassert_equal(get().fault, PUMP_FAULT_NONE);
}

ZTEST_SUITE(pump_script, NULL, NULL, before, NULL, NULL);

ZTEST(pump_script, test_the_script_of_the_issue)
{
	done(HOME "pump.move(5)\n" WAIT "print(pump.volume())");
	zassert_str_equal(output, "5.0");
	zassert_equal(syringe_get_volume(), 5000, "%d", syringe_get_volume());
}

ZTEST(pump_script, test_millilitres)
{
	done("pump.move(1/3)\n" WAIT "print(pump.volume())");
	zassert_equal(get().volume_ul, 333);
	zassert_str_equal(output, "0.333");
	done("pump.move(0.0005)\n" WAIT "pump.move(0)\n" WAIT);
	zassert_equal(get().volume_ul, 334);
	expect_error("pump.move(0.0004)", "t:1: bad argument #1 to 'move' (less than 1 ul)");
	expect_error("pump.move(0/0)", "out of range");
	expect_error("pump.move(1e30)", "out of range");
	expect_error("pump.move('much')", "number expected");
	expect_error("pump.move(1, 0)", "t:1: pump: the flow rate must be from 0.001 to 2.0 ml/s");
	expect_error("pump.move(1, 3)", "t:1: pump: the flow rate");
	done("pump.move(1, 0.5)\n" WAIT);
	zassert_equal(get().volume_ul, 1334);
}

ZTEST(pump_script, test_refused_volumes_give_the_line)
{
	expect_error("-- too much\npump.move(11)",
		     "t:2: pump: the volume does not fit, the syringe holds 0.0 of 10.0 ml");
	expect_error("pump.move(-1)", "t:1: pump: the volume does not fit");
	zassert_equal(syringe_get_volume(), 0);
}

ZTEST(pump_script, test_extra_arguments_are_refused)
{
	expect_error("pump.move(1, 1, 1)", "bad argument #3 to 'move' (too many arguments)");
	expect_error("pump.home(1)", "too many arguments");
	expect_error("pump.stop(true)", "too many arguments");
	expect_error("pump.finished(1)", "too many arguments");
	expect_error("pump.volume(1)", "too many arguments");
	zassert_equal(syringe_get_volume(), 0, "a refused command moved the pump");
}

ZTEST(pump_script, test_each_script_starts_without_a_command)
{
	expect_error("pump.finished()", "t:1: pump: this script gave no command");
	done("pump.move(1)\n" WAIT);
	expect_error("pump.finished()", "this script gave no command");
	/* A command of somebody else does not count. */
	expect_error("other.move(1000)\npump.finished()", "t:2: pump: this script gave no command");
}

ZTEST(pump_script, test_somebody_else_stops_the_movement)
{
	expect_error("pump.move(5)\nsleep(0.5) other.stop()\n" WAIT,
		     "t:3: pump: somebody else stopped the movement");
	/* Also if another movement follows at once. */
	expect_error("pump.move(-1)\nsleep(0.2) other.stop() other.move(100)\n" WAIT,
		     "t:3: pump: somebody else stopped the movement");
}

ZTEST(pump_script, test_somebody_else_moves_after_the_own_command)
{
	/* The own command ran to its end: a later one does not change this. */
	done("pump.move(1)\nwait_until(other.idle)\nother.move(2000)\n"
	     "assert(pump.finished() == true)\n");
	/* A command of somebody else never counts as the own one. */
	done("wait_until(other.idle)\n"
	     "pump.move(1)\n" WAIT "other.move(2000)\n"
	     "assert(pump.finished() == true)\n");
	/* The pump refuses the own command: nothing to mistake. */
	expect_error("wait_until(other.idle) other.move(1000)\npump.move(1)", "t:2: pump: busy");
}

ZTEST(pump_script, test_a_stop_is_not_lost_without_finished)
{
	/* The script did not ask. The next command raises the error, once. */
	done("pump.move(5)\nsleep(0.5) other.stop()\n"
	     "local ok, e = pcall(pump.move, 1)\n"
	     "assert(not ok and e:find('somebody else stopped'), e)\n"
	     "pump.move(1)\n" WAIT);
	expect_error("pump.move(1)\nsleep(0.1) other.stop()\npump.home()",
		     "t:3: pump: somebody else stopped the movement");
}

ZTEST(pump_script, test_the_pump_forgets_old_results)
{
	expect_error("pump.move(1)\nwait_until(other.idle)\n"
		     "for i = 1, 8 do other.move(1) wait_until(other.idle) end\n"
		     "pump.finished()",
		     "t:4: pump: the result of the last command is gone");
}

ZTEST(pump_script, test_own_stop)
{
	done("pump.move(5)\nsleep(0.5) pump.stop()\n"
	     "assert(pump.finished() == true)\n"
	     "pump.move(1)\n" WAIT);
	zassert_between_inclusive(get().volume_ul, 1900, 2200, "%d", get().volume_ul);
}

ZTEST(pump_script, test_two_functions_use_the_pump)
{
	done("parallel(\n"
	     "  function() pump.move(2) " WAIT " end,\n"
	     "  function() sleep(0.1) " WAIT " pump.move(3) " WAIT " end)\n");
	zassert_equal(syringe_get_volume(), 5000);
	expect_error("parallel(\n"
		     "  function() pump.move(2) " WAIT " end,\n"
		     "  function() sleep(0.1) pump.move(1) end)",
		     "pump: busy");
	/* The second function must not hide the stop of the first one. */
	before(NULL);
	expect_error("parallel(\n"
		     "  function() pump.move(5) " WAIT " end,\n"
		     "  function() sleep(0.5) other.stop() pump.move(1) end)",
		     "pump: somebody else stopped the movement");
}

ZTEST(pump_script, test_fault)
{
	expect_error("other.break_switch()\npump.move(5)\n" WAIT, "t:3: pump: end switch");
	expect_error("pump.finished()", "pump: end switch");
	expect_error("pump.volume()", "pump: end switch");
	expect_error("pump.move(1)", "pump: end switch");
	syringe_reset_switches();
	done(HOME "pump.move(1)\n" WAIT);
	zassert_equal(syringe_get_volume(), 1000);
}

ZTEST(pump_script, test_volume_needs_homing)
{
	done("pump.home()\nlocal ok, e = pcall(pump.volume)\n"
	     "assert(not ok and e:find('without homing'), e)\n" WAIT);
}

ZTEST(pump_script, test_abort_and_stop)
{
	int32_t volume;

	/* abort: the pump finishes at most the current volume. */
	start("function main() pump.move(2) " WAIT " pump.move(3) end\n"
	      "function teardown() pump.stop() end");
	k_msleep(500);
	zassert_ok(script_abort());
	expect_end(SCRIPT_ABORTED, 2000);
	k_msleep(3000);
	zassert_equal(syringe_get_volume(), 2000, "%d", syringe_get_volume());
	/* stop: teardown() stops the pump. */
	start("function main() pump.move(5) " WAIT " end\n"
	      "function teardown() pump.stop() end");
	k_msleep(500);
	zassert_ok(script_stop());
	expect_end(SCRIPT_STOPPED, 2000);
	volume = syringe_get_volume();
	k_msleep(1000);
	zassert_equal(syringe_get_volume(), volume, "the motor runs");
	zassert_true(volume < 4000, "%d", volume);
}

ZTEST(pump_script, test_heat_and_pump_at_the_same_time)
{
	int64_t begin = k_uptime_get();

	done("parallel(\n"
	     "  function() heater.set(37) wait_until(heater.reached, {timeout = 60}) end,\n"
	     "  function() pump.move(5) " WAIT " end)\n"
	     "print(pump.volume())\n");
	zassert_equal(syringe_get_volume(), 5000);
	/* Heating takes about 4.5 s and pumping 2.5 s: not one after the other. */
	zassert_true(k_uptime_get() - begin < 6000);
}

ZTEST(pump_script, test_stop_reports_a_failed_controller)
{
	expect_error(HOME "other.break_stop()\npump.stop()", "t:3: pump: cannot stop (error -5)");
	zassert_equal(get().fault, PUMP_FAULT_MOTOR);
}

ZTEST(pump_script, test_shell_stop_reports_a_failed_controller)
{
	const struct shell *sh = shell_backend_dummy_get_ptr();

	WAIT_FOR(shell_ready(sh), 1000000, k_msleep(10));
	stop_broken = true;
	zassert_equal(shell_execute_cmd(sh, "pump stop"), -EIO);
}
