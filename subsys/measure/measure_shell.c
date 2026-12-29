/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/* The shell binding of the measuring service. It knows the service and the shell. */

#include <errno.h>

#include <zephyr/shell/shell.h>

#include <bridle_assay/measure.h>

#define MAX_SECONDS (MEASURE_MAX_DURATION_MS / MSEC_PER_SEC)

static const char *result_name(const struct measure_state *state)
{
	if (state->recording == 0) {
		return "none";
	}
	if (state->activity == MEASURE_RECORDING) {
		return "running";
	}
	switch (state->result) {
	case MEASURE_FINISHED:
		return "finished";
	case MEASURE_STOPPED:
		return "stopped";
	case MEASURE_FAILED:
		return "failed";
	default:
		return "unknown";
	}
}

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

static int cmd_start(const struct shell *sh, size_t argc, char **argv)
{
	unsigned long seconds;
	int err = 0;
	int rc;

	ARG_UNUSED(argc);

	seconds = shell_strtoul(argv[1], 10, &err);
	if (err != 0 || seconds < 1 || seconds > MAX_SECONDS) {
		shell_error(sh, "Refused: the duration must be from 1 to %d whole seconds",
			    (int)MAX_SECONDS);
		return -EINVAL;
	}

	rc = measure_start((uint32_t)seconds * MSEC_PER_SEC, NULL);
	if (rc == -EBUSY) {
		shell_error(sh, "Refused: a recording runs");
	} else if (rc != 0) {
		struct measure_state state;

		measure_get(&state);
		shell_error(sh, "Refused: fault: %s", fault_name(state.fault));
	}

	return rc;
}

static int cmd_stop(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(sh);
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	measure_stop();

	return 0;
}

static int cmd_status(const struct shell *sh, size_t argc, char **argv)
{
	struct measure_state state;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	measure_get(&state);
	shell_print(sh, "recording: %s, samples: %u, missed: %u, lost: %u, fluid: %s, fault: %s",
		    result_name(&state), state.samples, state.missed, state.lost,
		    state.fluid ? "yes" : "no", fault_name(state.fault));

	for (size_t i = 0; i < measure_channels(); i++) {
		int32_t millivolt;

		if (measure_value(i, &millivolt) == 0) {
			shell_print(sh, "%s: %d mV", measure_channel_name(i), millivolt);
		}
	}

	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(measure_cmds,
			       SHELL_CMD_ARG(start, NULL, "Start a recording: start <seconds>",
					     cmd_start, 2, 0),
			       SHELL_CMD_ARG(stop, NULL, "Stop the recording", cmd_stop, 1, 0),
			       SHELL_CMD_ARG(status, NULL, "Show the state and the newest values",
					     cmd_status, 1, 0),
			       SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(measure, &measure_cmds, "Measuring", NULL);
