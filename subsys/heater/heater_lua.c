/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/* The script binding of the heater. It knows the heater and the script engine. */

#include <errno.h>
#include <stdint.h>

#include <zephyr/zbus/zbus.h>

#include <bridle/script/lua.h>
#include <bridle/script/script.h>

#include <bridle_assay/heater.h>

/* Above any real temperature, and safe to convert to millidegrees. */
#define CELSIUS_LIMIT 1000

static const char *fault_name(enum heater_fault fault)
{
	switch (fault) {
	case HEATER_FAULT_SENSOR:
		return "sensor failure";
	case HEATER_FAULT_OVERTEMPERATURE:
		return "above the limit";
	case HEATER_FAULT_DEVICE:
		return "device not ready";
	default:
		return "fault";
	}
}

static lua_Number celsius(int32_t mc)
{
	return (lua_Number)mc / 1000;
}

/* Lua ignores arguments that a function does not read. Thus reject them here. */
static void check_end(lua_State *L, int last)
{
	luaL_argcheck(L, lua_gettop(L) <= last, last + 1, "too many arguments");
}

static int range_error(lua_State *L)
{
	return luaL_error(L, "the target must be from %f to %f C",
			  (double)celsius(heater_min_target()),
			  (double)celsius(heater_max_target()));
}

static int l_set(lua_State *L)
{
	lua_Number target = luaL_checknumber(L, 1);
	struct heater_state state;
	int rc;

	check_end(L, 1);
	/* Also false for a value that is not a number. */
	if (!(target > -CELSIUS_LIMIT && target < CELSIUS_LIMIT)) {
		return range_error(L);
	}

	rc = heater_set((int32_t)(target * 1000 + (target < 0 ? -0.5f : 0.5f)));
	if (rc == -ERANGE) {
		return range_error(L);
	}
	if (rc != 0) {
		heater_get(&state);
		return luaL_error(L, "heater: %s", fault_name(state.fault));
	}

	return 0;
}

static int l_off(lua_State *L)
{
	int rc;

	check_end(L, 0);
	rc = heater_off();
	if (rc != 0) {
		return luaL_error(L, "heater: cannot switch off (error %d)", rc);
	}

	return 0;
}

/* Questions about a faulty heater are errors, so that no script waits for it. */
static void get_healthy(lua_State *L, struct heater_state *state)
{
	heater_get(state);
	if (state->fault != HEATER_FAULT_NONE) {
		luaL_error(L, "heater: %s", fault_name(state->fault));
	}
}

static int l_temperature(lua_State *L)
{
	struct heater_state state;

	check_end(L, 0);
	get_healthy(L, &state);
	lua_pushnumber(L, celsius(state.temperature_mc));

	return 1;
}

static int l_reached(lua_State *L)
{
	struct heater_state state;

	check_end(L, 0);
	get_healthy(L, &state);
	/* The fault is gone, but it switched the heater off. */
	if (state.trip != HEATER_FAULT_NONE) {
		return luaL_error(L, "heater: off after %s", fault_name(state.trip));
	}
	lua_pushboolean(L, state.reached);

	return 1;
}

static const luaL_Reg heater_funcs[] = {
	{"off", l_off}, {"reached", l_reached}, {"set", l_set}, {"temperature", l_temperature},
	{NULL, NULL},
};

SCRIPT_LUA_LIB_DEFINE(heater, heater_funcs);

/* A script that waits for the heater continues soon after a change. */
static void on_heater_state(const struct zbus_channel *chan)
{
	ARG_UNUSED(chan);

	script_state_changed();
}

ZBUS_LISTENER_DEFINE(heater_script_listener, on_heater_state);
ZBUS_CHAN_ADD_OBS(heater_chan, heater_script_listener, 0);
