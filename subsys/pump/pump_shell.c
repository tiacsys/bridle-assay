/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/* The shell binding of the syringe pump. It knows the pump and the shell. */

#include <errno.h>
#include <stdlib.h>

#include <zephyr/shell/shell.h>

#include <bridle_assay/pump.h>

static const char *activity_name(enum pump_activity activity)
{
	switch (activity) {
	case PUMP_IDLE:
		return "idle";
	case PUMP_HOMING:
		return "homing";
	case PUMP_MOVING:
		return "moving";
	default:
		return "unknown";
	}
}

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

static int parse(const struct shell *sh, const char *text, int32_t *value)
{
	char *end;
	long long number;

	errno = 0;
	number = strtoll(text, &end, 10);
	if (end == text || *end != '\0' || errno != 0 || number < INT32_MIN || number > INT32_MAX) {
		shell_error(sh, "Not a whole number: %s", text);
		return -EINVAL;
	}
	*value = (int32_t)number;

	return 0;
}

static void refuse(const struct shell *sh, int rc)
{
	struct pump_state state;

	pump_get(&state);
	switch (rc) {
	case -EINVAL:
		shell_error(sh, "Refused: the flow rate must be from 1 to %u ul/s",
			    pump_max_rate());
		break;
	case -ERANGE:
		shell_error(sh, "Refused: the syringe holds %d ul of %d ul", state.volume_ul,
			    pump_capacity());
		break;
	case -EBUSY:
		shell_error(sh, "Refused: the pump is busy");
		break;
	case -EPERM:
		shell_error(sh, "Refused: the pump is not homed, use: pump home");
		break;
	default:
		shell_error(sh, "Refused: fault: %s", fault_name(state.fault));
		break;
	}
}

static int cmd_home(const struct shell *sh, size_t argc, char **argv)
{
	int rc;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	rc = pump_home(NULL);
	if (rc != 0) {
		refuse(sh, rc);
	}

	return rc;
}

static int cmd_move(const struct shell *sh, size_t argc, char **argv)
{
	int32_t volume_ul;
	int32_t rate = (int32_t)pump_max_rate();
	int rc;

	if (parse(sh, argv[1], &volume_ul) != 0 || (argc > 2 && parse(sh, argv[2], &rate) != 0)) {
		return -EINVAL;
	}

	/* A negative rate must not turn into a large one. */
	rc = pump_move(volume_ul, rate < 0 ? 0 : (uint32_t)rate, NULL);
	if (rc != 0) {
		refuse(sh, rc);
	}

	return rc;
}

static int cmd_stop(const struct shell *sh, size_t argc, char **argv)
{
	int rc;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	rc = pump_stop();
	if (rc != 0) {
		shell_error(sh, "Cannot stop: error %d", rc);
	}

	return rc;
}

static int cmd_status(const struct shell *sh, size_t argc, char **argv)
{
	struct pump_state state;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	pump_get(&state);
	shell_print(sh,
		    "activity: %s, homed: %s, finished: %s, volume: %d ul, moved: %d ul, "
		    "fault: %s",
		    activity_name(state.activity), state.homed ? "yes" : "no",
		    state.finished ? "yes" : "no", state.volume_ul, state.moved_ul,
		    fault_name(state.fault));

	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(
	pump_cmds, SHELL_CMD_ARG(home, NULL, "Find the empty end of the syringe", cmd_home, 1, 0),
	SHELL_CMD_ARG(move, NULL,
		      "Draw (positive) or push out (negative): move <ul> [<ul per second>]",
		      cmd_move, 2, 1),
	SHELL_CMD_ARG(stop, NULL, "Stop at once", cmd_stop, 1, 0),
	SHELL_CMD_ARG(status, NULL, "Show the state", cmd_status, 1, 0), SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(pump, &pump_cmds, "Syringe pump", NULL);
