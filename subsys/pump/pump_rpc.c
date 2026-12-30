/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The RPC binding of the syringe pump. It knows the pump and the RPC service.
 * Volumes are in ml and flow rates in ml/s, as in scripts.
 *
 * A movement that a program started stops when the program is gone.
 */

#include <math.h>

#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

#include <bridle/rpc/rpc.h>

#include <bridle_assay/pump.h>

LOG_MODULE_DECLARE(pump, CONFIG_BRIDLE_ASSAY_PUMP_LOG_LEVEL);

/* The last command of the program, or 0 */
static atomic_t own_command;

struct movement {
	float volume;
	float rate;
};

struct command {
	uint32_t command;
};

struct outcome {
	const char *result;
	uint32_t latest;
};

struct status {
	const char *activity;
	bool homed;
	bool finished;
	float volume;
	float moved;
	const char *fault;
	uint32_t command;
	uint32_t ended;
	const char *result;
};

static const char *fault_name(enum pump_fault fault)
{
	switch (fault) {
	case PUMP_FAULT_NONE:
		return "none";
	case PUMP_FAULT_END_SWITCH:
		return "end switch";
	case PUMP_FAULT_HOMING:
		return "homing failed, check the empty switch";
	case PUMP_FAULT_MOTOR:
		return "motor failure";
	case PUMP_FAULT_DEVICE:
		return "device not ready";
	default:
		return "unknown";
	}
}

static const char *result_name(enum pump_result result)
{
	switch (result) {
	case PUMP_RUNNING:
		return "running";
	case PUMP_FINISHED:
		return "finished";
	case PUMP_STOPPED:
		return "stopped";
	case PUMP_FAILED:
		return "failed";
	default:
		/* The pump forgot it: newer commands came. */
		return "replaced";
	}
}

/* The error of pump_home() and pump_move() */
static int refuse(struct rpc_call *call, int rc)
{
	struct pump_state state;

	pump_get(&state);
	switch (rc) {
	case -EBUSY:
		return rpc_fail(call, RPC_ERROR_BUSY, NULL, "pump: busy with command %u",
				state.command);
	case -EPERM:
		return rpc_fail(call, RPC_ERROR_BAD_STATE, NULL, "pump: not homed, use pump.home");
	case -ERANGE:
		return rpc_fail(
			call, RPC_ERROR_OUT_OF_RANGE, "volume",
			"pump: the volume does not fit, the syringe holds %d.%03d of %d.%03d ml",
			(int)state.volume_ul / 1000, (int)state.volume_ul % 1000,
			(int)pump_capacity() / 1000, (int)pump_capacity() % 1000);
	default:
		return rpc_fail(call, RPC_ERROR_FAILED, NULL, "pump: %s", fault_name(state.fault));
	}
}

static int rpc_home(struct rpc_call *call, const struct rpc_none *params, struct command *result)
{
	int rc = pump_home(&result->command);

	ARG_UNUSED(params);

	if (rc != 0) {
		return refuse(call, rc);
	}
	atomic_set(&own_command, (atomic_val_t)result->command);

	return 0;
}

static int rpc_move(struct rpc_call *call, const struct movement *params, struct command *result)
{
	int32_t volume_ul = (int32_t)lroundf(params->volume * 1000);
	int rc;

	if (volume_ul == 0 && params->volume != 0) {
		return rpc_fail(call, RPC_ERROR_OUT_OF_RANGE, "volume", "pump: less than 0.001 ml");
	}

	rc = pump_move(volume_ul, (uint32_t)lroundf(params->rate * 1000), &result->command);
	if (rc != 0) {
		return refuse(call, rc);
	}
	atomic_set(&own_command, (atomic_val_t)result->command);

	return 0;
}

static int rpc_stop(struct rpc_call *call, const struct rpc_none *params, struct rpc_none *result)
{
	int rc = pump_stop();

	ARG_UNUSED(params);
	ARG_UNUSED(result);

	if (rc != 0) {
		return rpc_fail(call, RPC_ERROR_FAILED, NULL, "pump: cannot stop (error %d)", rc);
	}

	return 0;
}

static int rpc_result(struct rpc_call *call, const struct command *params, struct outcome *result)
{
	enum pump_result end = pump_command_result(params->command);
	struct pump_state state;

	/* After the result: then a number that the result knows is not newer than the last one. */
	pump_get(&state);
	if (params->command == 0 || params->command > state.command) {
		return rpc_fail(call, RPC_ERROR_NOT_FOUND, "command",
				"pump: there was no command %u", params->command);
	}
	result->result = result_name(end);
	result->latest = state.command;

	return 0;
}

static int rpc_status(struct rpc_call *call, const struct rpc_none *params, struct status *result)
{
	static const char *const activities[] = {
		[PUMP_IDLE] = "idle",
		[PUMP_HOMING] = "homing",
		[PUMP_MOVING] = "moving",
	};
	struct pump_state state;

	ARG_UNUSED(call);
	ARG_UNUSED(params);

	pump_get(&state);
	result->activity = activities[state.activity];
	result->homed = state.homed;
	result->finished = state.finished;
	/* As in scripts: without homing, or after a fault, the volume is not known. */
	result->volume =
		state.homed && state.fault == PUMP_FAULT_NONE ? state.volume_ul / 1000.0f : NAN;
	result->moved = state.moved_ul / 1000.0f;
	result->fault = fault_name(state.fault);
	result->command = state.command;
	result->ended = state.ended;
	result->result = state.ended != 0 ? result_name(state.result) : "none";

	return 0;
}

/* One syringe in either direction. */
static struct rpc_limits volume_limits(void)
{
	return (struct rpc_limits){-pump_capacity() / 1000.0, pump_capacity() / 1000.0};
}

static struct rpc_limits rate_limits(void)
{
	return (struct rpc_limits){0.001, pump_max_rate() / 1000.0};
}

static double rate_default(void)
{
	return pump_max_rate() / 1000.0;
}

RPC_GROUP_DEFINE(pump, "Moves liquid with a syringe");

RPC_METHOD_DEFINE(pump, home, RPC_CONTROLS, "Find the empty end, and empty the syringe", rpc_home,
		  RPC_NO_PARAMS,
		  RPC_RESULT(struct command, RPC_FIELD(command, "", "Number for pump.result")));

RPC_METHOD_DEFINE(pump, move, RPC_CONTROLS, "Start to move a volume", rpc_move,
		  RPC_PARAMS(struct movement,
			     RPC_PARAM(volume, "ml", RPC_LIMITS_FROM(volume_limits), RPC_REQUIRED,
				       "Draw in, or push out if negative"),
			     RPC_PARAM(rate, "ml/s", RPC_LIMITS_FROM(rate_limits),
				       RPC_DEFAULT_FROM(rate_default), "Flow rate")),
		  RPC_RESULT(struct command, RPC_FIELD(command, "", "Number for pump.result")));

RPC_METHOD_DEFINE(pump, stop, RPC_CONTROLS, "Stop at once", rpc_stop, RPC_NO_PARAMS, RPC_NO_RESULT);

RPC_METHOD_DEFINE(pump, result, RPC_READS, "Tell how a command ended", rpc_result,
		  RPC_PARAMS(struct command, RPC_PARAM(command, "", RPC_NO_LIMITS, RPC_REQUIRED,
						       "Number from pump.home or pump.move")),
		  RPC_RESULT(struct outcome,
			     RPC_FIELD(result, "",
				       "running, finished, stopped, failed or replaced"),
			     RPC_FIELD(latest, "", "Number of the newest command")));

RPC_METHOD_DEFINE(pump, status, RPC_READS, "Show the state", rpc_status, RPC_NO_PARAMS,
		  RPC_RESULT(struct status, RPC_FIELD(activity, "", "idle, homing or moving"),
			     RPC_FIELD(homed, "", "The position is known"),
			     RPC_FIELD(finished, "", "The last command ran to its end"),
			     RPC_FIELD(volume, "ml", "Volume in the syringe, if known"),
			     RPC_FIELD(moved, "ml", "Volume of the last move"),
			     RPC_FIELD(fault, "", "Current fault, or none"),
			     RPC_FIELD(command, "", "Number of the newest command"),
			     RPC_FIELD(ended, "", "Newest command that ended"),
			     RPC_FIELD(result, "", "How it ended, or none")));

/*
 * A movement of the program is never a movement of a script or of the shell, so
 * it can stop at any time. Must not wait.
 */
static void client_gone(enum rpc_end end)
{
	uint32_t command = (uint32_t)atomic_clear(&own_command);
	int rc;

	ARG_UNUSED(end);

	if (command == 0) {
		return;
	}
	rc = pump_stop_command(command);
	if (rc == 0) {
		LOG_WRN("pump stopped, the program is gone");
	} else if (rc != -ESRCH) {
		LOG_ERR("cannot stop the pump: %d", rc);
	}
}
RPC_LISTENER_DEFINE(pump_rpc_client_gone, client_gone);
