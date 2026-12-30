/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The RPC binding of the measuring service. It knows the service and the RPC
 * service. Times are in seconds and values in mV, as in scripts.
 *
 * A recording has no output. Thus it goes on when the program is gone.
 */

#include <errno.h>
#include <math.h>
#include <string.h>

#include <zephyr/kernel.h>

#include <bridle/rpc/rpc.h>

#include <bridle_assay/measure.h>

struct start {
	float duration;
};

struct recording {
	uint32_t recording;
};

struct outcome {
	const char *result;
	uint32_t missed;
	uint32_t latest;
};

struct channel {
	const char *channel;
};

struct value {
	int32_t value;
};

struct index {
	uint32_t index;
};

struct name {
	const char *name;
};

struct status {
	const char *activity;
	const char *fault;
	bool fluid;
	float fluid_time;
	uint32_t recording;
	uint32_t ended;
	const char *result;
	uint32_t samples;
	uint32_t missed;
	uint32_t lost;
};

static const char *fault_name(enum measure_fault fault)
{
	switch (fault) {
	case MEASURE_FAULT_NONE:
		return "none";
	case MEASURE_FAULT_ADC:
		return "the ADC gives no samples";
	case MEASURE_FAULT_DEVICE:
		return "device not ready";
	default:
		return "unknown";
	}
}

static const char *result_name(enum measure_result result)
{
	switch (result) {
	case MEASURE_RUNNING:
		return "running";
	case MEASURE_FINISHED:
		return "finished";
	case MEASURE_STOPPED:
		return "stopped";
	case MEASURE_FAILED:
		return "failed";
	default:
		/* The service forgot it: newer recordings came. */
		return "replaced";
	}
}

static int fault_error(struct rpc_call *call)
{
	struct measure_state state;

	measure_get(&state);

	return rpc_fail(call, RPC_ERROR_FAILED, NULL, "measure: %s", fault_name(state.fault));
}

static int rpc_start(struct rpc_call *call, const struct start *params, struct recording *result)
{
	int rc = measure_start((uint32_t)lroundf(params->duration * MSEC_PER_SEC),
			       &result->recording);

	switch (rc) {
	case 0:
		return 0;
	case -EBUSY:
		return rpc_fail(call, RPC_ERROR_BUSY, NULL, "measure: a recording runs");
	case -EINVAL:
		return rpc_fail(call, RPC_ERROR_OUT_OF_RANGE, "duration",
				"measure: the duration is out of range");
	default:
		return fault_error(call);
	}
}

static int rpc_stop(struct rpc_call *call, const struct rpc_none *params, struct rpc_none *result)
{
	ARG_UNUSED(call);
	ARG_UNUSED(params);
	ARG_UNUSED(result);

	measure_stop();

	return 0;
}

static int rpc_result(struct rpc_call *call, const struct recording *params, struct outcome *result)
{
	uint32_t missed = 0;
	enum measure_result end = measure_recording_result(params->recording, &missed);
	struct measure_state state;

	/* After the result, as for the pump. */
	measure_get(&state);
	if (params->recording == 0 || params->recording > state.recording) {
		return rpc_fail(call, RPC_ERROR_NOT_FOUND, "recording",
				"measure: there was no recording %u", params->recording);
	}
	result->result = result_name(end);
	result->missed = missed;
	result->latest = state.recording;

	return 0;
}

static int rpc_value(struct rpc_call *call, const struct channel *params, struct value *result)
{
	for (size_t i = 0; i < measure_channels(); i++) {
		if (strcmp(params->channel, measure_channel_name(i)) != 0) {
			continue;
		}
		if (measure_value(i, &result->value) != 0) {
			return fault_error(call);
		}
		return 0;
	}

	return rpc_fail(call, RPC_ERROR_NOT_FOUND, "channel", "measure: there is no channel '%s'",
			params->channel);
}

static int rpc_channel(struct rpc_call *call, const struct index *params, struct name *result)
{
	result->name = measure_channel_name(params->index);
	if (result->name == NULL) {
		return rpc_fail(call, RPC_ERROR_NOT_FOUND, "index",
				"measure: there are %u channels", (unsigned int)measure_channels());
	}

	return 0;
}

static int rpc_status(struct rpc_call *call, const struct rpc_none *params, struct status *result)
{
	struct measure_state state;

	ARG_UNUSED(call);
	ARG_UNUSED(params);

	measure_get(&state);
	result->activity = state.activity == MEASURE_RECORDING ? "recording" : "idle";
	result->fault = fault_name(state.fault);
	result->fluid = state.fluid;
	result->fluid_time = state.fluid_us / 1e6f;
	result->recording = state.recording;
	result->ended = state.ended;
	result->result = state.ended != 0 ? result_name(state.result) : "none";
	result->samples = state.samples;
	result->missed = state.missed;
	result->lost = state.lost;

	return 0;
}

/* From one sampling period to the longest recording, in seconds. */
static struct rpc_limits duration_limits(void)
{
	return (struct rpc_limits){
		(double)CONFIG_BRIDLE_ASSAY_MEASURE_PERIOD_MS / MSEC_PER_SEC,
		MEASURE_MAX_DURATION_MS / MSEC_PER_SEC,
	};
}

RPC_GROUP_DEFINE(measure, "Records the signals and detects fluid");

RPC_METHOD_DEFINE(measure, start, RPC_CONTROLS, "Start a recording", rpc_start,
		  RPC_PARAMS(struct start,
			     RPC_PARAM(duration, "s", RPC_LIMITS_FROM(duration_limits),
				       RPC_REQUIRED, "Duration of the recording")),
		  RPC_RESULT(struct recording,
			     RPC_FIELD(recording, "", "Number for measure.result")));

RPC_METHOD_DEFINE(measure, stop, RPC_CONTROLS, "Stop the recording, if one runs", rpc_stop,
		  RPC_NO_PARAMS, RPC_NO_RESULT);

RPC_METHOD_DEFINE(measure, result, RPC_READS, "Tell how a recording ended", rpc_result,
		  RPC_PARAMS(struct recording, RPC_PARAM(recording, "", RPC_NO_LIMITS, RPC_REQUIRED,
							 "Number from measure.start")),
		  RPC_RESULT(struct outcome,
			     RPC_FIELD(result, "",
				       "running, finished, stopped, failed or replaced"),
			     RPC_FIELD(missed, "", "Missing samples so far"),
			     RPC_FIELD(latest, "", "Number of the newest recording")));

RPC_METHOD_DEFINE(measure, value, RPC_READS, "Read the newest value of a channel", rpc_value,
		  RPC_PARAMS(struct channel, RPC_PARAM(channel, "", RPC_NO_LIMITS, RPC_REQUIRED,
						       "Name of the channel")),
		  RPC_RESULT(struct value, RPC_FIELD(value, "mV", "Newest value")));

RPC_METHOD_DEFINE(measure, channel, RPC_READS, "Tell the name of a channel", rpc_channel,
		  RPC_PARAMS(struct index, RPC_PARAM(index, "", RPC_NO_LIMITS, RPC_REQUIRED,
						     "Number of the channel, from 0")),
		  RPC_RESULT(struct name, RPC_FIELD(name, "", "Name of the channel")));

RPC_METHOD_DEFINE(measure, status, RPC_READS, "Show the state", rpc_status, RPC_NO_PARAMS,
		  RPC_RESULT(struct status, RPC_FIELD(activity, "", "idle or recording"),
			     RPC_FIELD(fault, "", "Current fault, or none"),
			     RPC_FIELD(fluid, "", "The detector sees fluid"),
			     RPC_FIELD(fluid_time, "s", "Last change of fluid, 0: none"),
			     RPC_FIELD(recording, "", "Number of the newest recording"),
			     RPC_FIELD(ended, "", "Newest recording that ended"),
			     RPC_FIELD(result, "", "How it ended, or none"),
			     RPC_FIELD(samples, "", "Samples of the newest one so far"),
			     RPC_FIELD(missed, "", "Samples that were late or failed"),
			     RPC_FIELD(lost, "", "Samples that a listener missed")));
