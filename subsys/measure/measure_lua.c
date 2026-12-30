/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The script binding of the measuring service. It knows the service and the
 * script engine. Scripts use seconds and millivolts.
 *
 * The binding keeps the number of the last recording of the script, so that a
 * recording of somebody else never counts as the own one. This is kept in the
 * Lua state: each script starts without a recording.
 */

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <zephyr/zbus/zbus.h>

#include <bridle/script/lua.h>
#include <bridle/script/script.h>

#include <bridle_assay/measure.h>

#define MAX_SECONDS (MEASURE_MAX_DURATION_MS / MSEC_PER_SEC)

struct own_recording {
	uint32_t number; /* 0: the script started no recording */
	/* MEASURE_RUNNING until the binding saw the end */
	enum measure_result result;
	uint32_t missed;
	/* The script got the error for a recording that did not run to its end. */
	bool reported;
};

static struct own_recording *own_recording(lua_State *L)
{
	static const char key;
	struct own_recording *own;

	if (lua_rawgetp(L, LUA_REGISTRYINDEX, &key) != LUA_TUSERDATA) {
		own = lua_newuserdatauv(L, sizeof(*own), 0);
		*own = (struct own_recording){0};
		lua_rawsetp(L, LUA_REGISTRYINDEX, &key);
	} else {
		own = lua_touserdata(L, -1);
	}
	lua_pop(L, 1);

	return own;
}

/* Look how the own recording ended. Keep it: the service forgets old numbers. */
static void look(struct own_recording *own)
{
	if (own->number != 0 && own->result == MEASURE_RUNNING) {
		own->result = measure_recording_result(own->number, &own->missed);
	}
}

static int end_error(lua_State *L, struct own_recording *own)
{
	own->reported = true;

	switch (own->result) {
	case MEASURE_STOPPED:
		return luaL_error(L, "measure: somebody else stopped the recording");
	case MEASURE_FAILED:
		return luaL_error(L, "measure: the recording failed, the ADC gave no samples");
	default:
		return luaL_error(L, "measure: the result of the recording is gone");
	}
}

/* Lua ignores arguments that a function does not read. Thus reject them here. */
static void check_end(lua_State *L, int last)
{
	luaL_argcheck(L, lua_gettop(L) <= last, last + 1, "too many arguments");
}

static int fault_error(lua_State *L, enum measure_fault fault)
{
	return luaL_error(L, "measure: %s",
			  fault == MEASURE_FAULT_DEVICE ? "device not ready"
							: "the ADC gives no samples");
}

static int l_start(lua_State *L)
{
	lua_Number seconds = luaL_checknumber(L, 1);
	struct own_recording *own = own_recording(L);
	struct measure_state state;
	uint32_t number;
	int rc = -EINVAL;

	check_end(L, 1);

	/*
	 * A script must not go on with a broken recording, also if it did not ask.
	 * It gets the error of the last one once.
	 */
	look(own);
	if (own->number != 0 && own->result != MEASURE_RUNNING && own->result != MEASURE_FINISHED &&
	    !own->reported) {
		return end_error(L, own);
	}

	/* Also false for a value that is not a number. */
	if (seconds > 0 && seconds <= MAX_SECONDS) {
		rc = measure_start((uint32_t)(seconds * MSEC_PER_SEC + (lua_Number)0.5), &number);
	}
	switch (rc) {
	case 0:
		*own = (struct own_recording){.number = number};
		return 0;
	case -EINVAL:
		return luaL_error(L, "measure: the duration must be from %f to %d s",
				  (double)CONFIG_BRIDLE_ASSAY_MEASURE_PERIOD_MS / MSEC_PER_SEC,
				  (int)MAX_SECONDS);
	case -EBUSY:
		return luaL_error(L, "measure: a recording runs");
	default:
		measure_get(&state);
		return fault_error(L, state.fault);
	}
}

static int l_stop(lua_State *L)
{
	struct own_recording *own = own_recording(L);

	check_end(L, 0);
	look(own);
	measure_stop();
	/* A recording that the script stops itself counts as ended. */
	if (own->number != 0 && own->result == MEASURE_RUNNING) {
		look(own);
		if (own->result == MEASURE_STOPPED) {
			own->result = MEASURE_FINISHED;
		}
	}

	return 0;
}

/* The own recording. Raise an error if there is none, or if it is broken. */
static struct own_recording *good_recording(lua_State *L)
{
	struct own_recording *own = own_recording(L);

	check_end(L, 0);
	look(own);
	if (own->number == 0) {
		luaL_error(L, "measure: this script started no recording");
	}
	if (own->result != MEASURE_RUNNING && own->result != MEASURE_FINISHED) {
		end_error(L, own);
	}

	return own;
}

static int l_finished(lua_State *L)
{
	lua_pushboolean(L, good_recording(L)->result == MEASURE_FINISHED);

	return 1;
}

static int l_missed(lua_State *L)
{
	lua_pushinteger(L, good_recording(L)->missed);

	return 1;
}

static int l_fluid(lua_State *L)
{
	struct measure_state state;

	check_end(L, 0);
	measure_get(&state);
	if (state.fault != MEASURE_FAULT_NONE) {
		return fault_error(L, state.fault);
	}
	lua_pushboolean(L, state.fluid);

	return 1;
}

/* Also a recording of somebody else. */
static int l_recording(lua_State *L)
{
	struct measure_state state;

	check_end(L, 0);
	measure_get(&state);
	lua_pushboolean(L, state.activity == MEASURE_RECORDING);

	return 1;
}

static int l_value(lua_State *L)
{
	const char *name = luaL_checkstring(L, 1);
	struct measure_state state;
	int32_t millivolt;

	check_end(L, 1);
	for (size_t i = 0; i < measure_channels(); i++) {
		if (strcmp(name, measure_channel_name(i)) != 0) {
			continue;
		}
		if (measure_value(i, &millivolt) != 0) {
			measure_get(&state);
			return fault_error(L, state.fault);
		}
		lua_pushinteger(L, millivolt);
		return 1;
	}

	return luaL_error(L, "measure: there is no channel '%s'", name);
}

static const luaL_Reg measure_funcs[] = {
	{"finished", l_finished},   {"fluid", l_fluid}, {"missed", l_missed},
	{"recording", l_recording}, {"start", l_start}, {"stop", l_stop},
	{"value", l_value},         {NULL, NULL},
};

SCRIPT_LUA_LIB_DEFINE(measure, measure_funcs);

/* A script that waits for the detector or for the end continues soon after it. */
static void on_measure_state(const struct zbus_channel *chan)
{
	ARG_UNUSED(chan);

	script_state_changed();
}

ZBUS_LISTENER_DEFINE(measure_script_listener, on_measure_state);
ZBUS_CHAN_ADD_OBS(measure_chan, measure_script_listener, 0);
