/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The script binding of the syringe pump. It knows the pump and the script
 * engine. Scripts use millilitres.
 *
 * The binding keeps the number of the last command of the script, so that a
 * command from somebody else never counts as the own one. This is kept in the
 * Lua state: each script starts without a command.
 */

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

#include <zephyr/zbus/zbus.h>

#include <bridle/script/lua.h>
#include <bridle/script/script.h>

#include <bridle_assay/pump.h>

/* Above any syringe and any flow rate, and safe to convert to microlitres. */
#define ML_LIMIT 1000000

struct own_command {
	uint32_t number; /* 0: the script gave no command */
	/* PUMP_RUNNING until the binding saw the end */
	enum pump_result result;
	/* The script got the error for a command that did not run to its end. */
	bool reported;
};

static const char *fault_name(enum pump_fault fault)
{
	switch (fault) {
	case PUMP_FAULT_END_SWITCH:
		return "end switch";
	case PUMP_FAULT_HOMING:
		return "homing failed";
	case PUMP_FAULT_MOTOR:
		return "motor failure";
	case PUMP_FAULT_DEVICE:
		return "device not ready";
	default:
		return "fault";
	}
}

static struct own_command *own_command(lua_State *L)
{
	static const char key;
	struct own_command *own;

	if (lua_rawgetp(L, LUA_REGISTRYINDEX, &key) != LUA_TUSERDATA) {
		own = lua_newuserdatauv(L, sizeof(*own), 0);
		*own = (struct own_command){0};
		lua_rawsetp(L, LUA_REGISTRYINDEX, &key);
	} else {
		own = lua_touserdata(L, -1);
	}
	lua_pop(L, 1);

	return own;
}

/* Look how the own command ended. Keep it: the pump forgets old numbers. */
static void look(struct own_command *own)
{
	if (own->number != 0 && own->result == PUMP_RUNNING) {
		own->result = pump_command_result(own->number);
	}
}

static int end_error(lua_State *L, struct own_command *own)
{
	own->reported = true;

	switch (own->result) {
	case PUMP_STOPPED:
		return luaL_error(L, "pump: somebody else stopped the movement");
	case PUMP_FAILED:
		return luaL_error(L, "pump: the last command failed");
	default:
		return luaL_error(L, "pump: the result of the last command is gone");
	}
}

/*
 * Before a new command: a script must not go on with a wrong volume, also if
 * it did not ask. It gets the error of the last command once.
 */
static struct own_command *before_command(lua_State *L)
{
	struct own_command *own = own_command(L);

	look(own);
	if (own->number != 0) {
		if (own->result == PUMP_RUNNING) {
			luaL_error(L, "pump: busy");
		}
		if (own->result != PUMP_FINISHED && !own->reported) {
			end_error(L, own);
		}
	}

	return own;
}

/* Lua ignores arguments that a function does not read. Thus reject them here. */
static void check_end(lua_State *L, int last)
{
	luaL_argcheck(L, lua_gettop(L) <= last, last + 1, "too many arguments");
}

static int command_error(lua_State *L, int rc)
{
	struct pump_state state;

	pump_get(&state);
	switch (rc) {
	case -EBUSY:
		return luaL_error(L, "pump: busy");
	case -EPERM:
		return luaL_error(L, "pump: not homed, use pump.home()");
	case -ERANGE:
		return luaL_error(L, "pump: the volume does not fit, the syringe holds %f of %f ml",
				  (double)state.volume_ul / 1000, (double)pump_capacity() / 1000);
	default:
		return luaL_error(L, "pump: %s", fault_name(state.fault));
	}
}

static void accepted(struct own_command *own, uint32_t number)
{
	*own = (struct own_command){.number = number};
}

/* Millilitres to the nearest microlitre. */
static int32_t microlitres(lua_State *L, int index)
{
	lua_Number ml = luaL_checknumber(L, index);

	/* Also false for a value that is not a number. */
	if (!(ml > -ML_LIMIT && ml < ML_LIMIT)) {
		luaL_argerror(L, index, "out of range");
	}

	return (int32_t)(ml * 1000 + (ml < 0 ? -0.5f : 0.5f));
}

static int l_home(lua_State *L)
{
	struct own_command *own;
	uint32_t number;
	int rc;

	check_end(L, 0);
	own = before_command(L);
	rc = pump_home(&number);
	if (rc != 0) {
		return command_error(L, rc);
	}
	accepted(own, number);

	return 0;
}

static int l_move(lua_State *L)
{
	int32_t volume_ul = microlitres(L, 1);
	int32_t rate = (int32_t)pump_max_rate();
	struct own_command *own;
	uint32_t number;
	int rc;

	check_end(L, 2);
	if (volume_ul == 0 && lua_tonumber(L, 1) != 0) {
		return luaL_argerror(L, 1, "less than 1 ul");
	}
	if (!lua_isnoneornil(L, 2)) {
		rate = microlitres(L, 2);
		if (rate < 1 || (uint32_t)rate > pump_max_rate()) {
			return luaL_error(L, "pump: the flow rate must be from 0.001 to %f ml/s",
					  (double)pump_max_rate() / 1000);
		}
	}

	own = before_command(L);
	rc = pump_move(volume_ul, (uint32_t)rate, &number);
	if (rc != 0) {
		return command_error(L, rc);
	}
	accepted(own, number);

	return 0;
}

static int l_stop(lua_State *L)
{
	struct own_command *own;
	int rc;

	check_end(L, 0);
	own = own_command(L);
	/* A command that the script stops itself counts as ended. */
	look(own);
	rc = pump_stop();
	if (rc != 0) {
		return luaL_error(L, "pump: cannot stop (error %d)", rc);
	}
	if (own->number != 0 && own->result == PUMP_RUNNING) {
		own->result = PUMP_FINISHED;
	}

	return 0;
}

static int l_finished(lua_State *L)
{
	struct own_command *own = own_command(L);
	struct pump_state state;

	check_end(L, 0);
	look(own);
	pump_get(&state);
	if (state.fault != PUMP_FAULT_NONE) {
		own->reported = true;
		return luaL_error(L, "pump: %s", fault_name(state.fault));
	}
	if (own->number == 0) {
		return luaL_error(L, "pump: this script gave no command");
	}
	if (own->result != PUMP_RUNNING && own->result != PUMP_FINISHED) {
		return end_error(L, own);
	}
	lua_pushboolean(L, own->result == PUMP_FINISHED);

	return 1;
}

static int l_volume(lua_State *L)
{
	struct pump_state state;

	check_end(L, 0);
	pump_get(&state);
	if (state.fault != PUMP_FAULT_NONE) {
		return luaL_error(L, "pump: %s", fault_name(state.fault));
	}
	if (!state.homed) {
		return luaL_error(L, "pump: the volume is not known without homing");
	}
	lua_pushnumber(L, (lua_Number)state.volume_ul / 1000);

	return 1;
}

static const luaL_Reg pump_funcs[] = {
	{"finished", l_finished}, {"home", l_home},     {"move", l_move},
	{"stop", l_stop},         {"volume", l_volume}, {NULL, NULL},
};

SCRIPT_LUA_LIB_DEFINE(pump, pump_funcs);

/* A script that waits for the pump continues soon after a change. */
static void on_pump_state(const struct zbus_channel *chan)
{
	ARG_UNUSED(chan);

	script_state_changed();
}

ZBUS_LISTENER_DEFINE(pump_script_listener, on_pump_state);
ZBUS_CHAN_ADD_OBS(pump_chan, pump_script_listener, 0);
