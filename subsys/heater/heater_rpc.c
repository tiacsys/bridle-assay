/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The RPC binding of the heater. It knows the heater and the RPC service, and
 * asks the script engine only if a script runs. Temperatures are in °C.
 *
 * A heater that a program switched on goes off when the program is gone. During
 * a script, it goes off at the end of the script: the script can use it. A
 * prompt is not such a script, it can stay open without any end.
 */

#include <math.h>

#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

#include <bridle/rpc/rpc.h>
#ifdef CONFIG_SCRIPT
#include <bridle/script/script.h>
#endif

#include <bridle_assay/heater.h>

LOG_MODULE_DECLARE(heater, CONFIG_BRIDLE_ASSAY_HEATER_LOG_LEVEL);

/* The setting of the program, or 0. See heater_set_numbered(). */
static atomic_t own_setting;
/* The program is gone, and its setting is not switched off yet. */
static atomic_t gone;

struct target {
	float target;
};

struct status {
	bool on;
	float temperature;
	float target;
	bool reached;
	const char *fault;
	const char *trip;
};

static const char *fault_name(enum heater_fault fault)
{
	switch (fault) {
	case HEATER_FAULT_NONE:
		return "none";
	case HEATER_FAULT_SENSOR:
		return "sensor failure";
	case HEATER_FAULT_OVERTEMPERATURE:
		return "above the limit";
	case HEATER_FAULT_DEVICE:
		return "device not ready";
	default:
		return "unknown";
	}
}

static struct rpc_limits target_limits(void)
{
	return (struct rpc_limits){heater_min_target() / 1000.0, heater_max_target() / 1000.0};
}

static int rpc_set(struct rpc_call *call, const struct target *params, struct rpc_none *result)
{
	uint32_t setting;
	int rc;

	ARG_UNUSED(result);

	rc = heater_set_numbered((int32_t)lroundf(params->target * 1000), &setting);
	if (rc == -EIO) {
		struct heater_state state;

		heater_get(&state);
		return rpc_fail(call, RPC_ERROR_FAILED, NULL, "heater: %s",
				fault_name(state.fault));
	}
	if (rc != 0) {
		return rc;
	}

	atomic_set(&own_setting, (atomic_val_t)setting);
	atomic_clear(&gone);

	return 0;
}

static int rpc_off(struct rpc_call *call, const struct rpc_none *params, struct rpc_none *result)
{
	int rc = heater_off();

	ARG_UNUSED(params);
	ARG_UNUSED(result);

	if (rc != 0) {
		return rpc_fail(call, RPC_ERROR_FAILED, NULL,
				"heater: cannot switch off (error %d)", rc);
	}

	return 0;
}

static int rpc_status(struct rpc_call *call, const struct rpc_none *params, struct status *result)
{
	struct heater_state state;

	ARG_UNUSED(call);
	ARG_UNUSED(params);

	heater_get(&state);
	result->on = state.on;
	/* Without a sensor, there is no temperature. */
	result->temperature =
		state.fault == HEATER_FAULT_SENSOR || state.fault == HEATER_FAULT_DEVICE
			? NAN
			: state.temperature_mc / 1000.0f;
	result->target = state.target_mc / 1000.0f;
	result->reached = state.reached;
	result->fault = fault_name(state.fault);
	result->trip = fault_name(state.trip);

	return 0;
}

RPC_GROUP_DEFINE(heater, "Keeps the block at a temperature");

RPC_METHOD_DEFINE(heater, set, RPC_CONTROLS, "Set a target and switch the heater on", rpc_set,
		  RPC_PARAMS(struct target, RPC_PARAM(target, "°C", RPC_LIMITS_FROM(target_limits),
						      RPC_REQUIRED, "Temperature to hold")),
		  RPC_NO_RESULT);

RPC_METHOD_DEFINE(heater, off, RPC_CONTROLS, "Switch the heater off", rpc_off, RPC_NO_PARAMS,
		  RPC_NO_RESULT);

RPC_METHOD_DEFINE(heater, status, RPC_READS, "Show the state", rpc_status, RPC_NO_PARAMS,
		  RPC_RESULT(struct status, RPC_FIELD(on, "", "The heater holds the target"),
			     RPC_FIELD(temperature, "°C", "Measured temperature"),
			     RPC_FIELD(target, "°C", "Last accepted target"),
			     RPC_FIELD(reached, "", "The temperature is at the target"),
			     RPC_FIELD(fault, "", "Current fault, or none"),
			     RPC_FIELD(trip, "", "Fault that switched it off, or none")));

/* Switch off what the program that is gone switched on, if nobody set the heater since. */
static void switch_off_own(void)
{
	uint32_t setting = (uint32_t)atomic_get(&own_setting);

	if (atomic_cas(&gone, 1, 0) && setting != 0) {
		int rc = heater_off_setting(setting);

		if (rc == 0) {
			LOG_WRN("heater switched off, the program is gone");
		} else if (rc != -ESRCH) {
			LOG_ERR("cannot switch the heater off: %d", rc);
		}
	}
}

#ifdef CONFIG_SCRIPT
/* The script can use the heat. A prompt alone does not count. */
static bool script_uses_heater(void)
{
	struct script_status status;

	return script_status_get(&status, NULL, 0) == 0 && status.phase != SCRIPT_PHASE_REPL;
}

static void check_again(struct k_work *work);

/*
 * A prompt that is just starting looks like a script, and it sends no report
 * until its end. So look again while the heater waits.
 */
static K_WORK_DELAYABLE_DEFINE(recheck, check_again);

static void switch_off_when_unused(void)
{
	if (atomic_get(&gone) != 0 && script_uses_heater()) {
		(void)k_work_reschedule(&recheck, K_MSEC(100));
		return;
	}
	switch_off_own();
}

static void check_again(struct k_work *work)
{
	ARG_UNUSED(work);

	switch_off_when_unused();
}
#endif

/* Must not wait: the other listeners of the RPC service run after this one. */
static void client_gone(enum rpc_end end)
{
	ARG_UNUSED(end);

	/* First the flag: a script can end at any time, and then it looks at it. */
	atomic_set(&gone, 1);
#ifdef CONFIG_SCRIPT
	switch_off_when_unused();
#else
	switch_off_own();
#endif
}
RPC_LISTENER_DEFINE(heater_rpc_client_gone, client_gone);

#ifdef CONFIG_SCRIPT
static void script_ended(const struct script_report *report)
{
	ARG_UNUSED(report);

	switch_off_own();
}
SCRIPT_LISTENER_DEFINE(heater_rpc_script_ended, NULL, script_ended);
#endif
