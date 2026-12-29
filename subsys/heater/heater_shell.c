/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/* The shell binding of the heater. It knows the heater and the shell. */

#include <ctype.h>
#include <stdlib.h>

#include <zephyr/shell/shell.h>

#include <bridle_assay/heater.h>

/* The form is "37" or "37.5", with up to three digits on each side. */
static int parse_millicelsius(const char *text, int32_t *value_mc)
{
	int32_t sign = 1;
	int32_t degrees = 0;
	int32_t fraction = 0;
	int count = 0;

	if (*text == '-') {
		sign = -1;
		text++;
	}

	while (isdigit((unsigned char)*text) && count < 3) {
		degrees = degrees * 10 + (*text++ - '0');
		count++;
	}
	if (count == 0) {
		return -EINVAL;
	}

	if (*text == '.') {
		text++;
		for (int scale = 100; isdigit((unsigned char)*text) && scale > 0; scale /= 10) {
			fraction += (*text++ - '0') * scale;
		}
	}
	if (*text != '\0') {
		return -EINVAL;
	}

	*value_mc = sign * (degrees * 1000 + fraction);

	return 0;
}

#define TEMPERATURE_FMT     "%s%d.%03d C"
#define TEMPERATURE_ARG(mc) ((mc) < 0 ? "-" : ""), abs((mc) / 1000), abs((mc) % 1000)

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

static int cmd_set(const struct shell *sh, size_t argc, char **argv)
{
	struct heater_state state;
	int32_t target_mc;
	int rc;

	ARG_UNUSED(argc);

	if (parse_millicelsius(argv[1], &target_mc) != 0) {
		shell_error(sh, "Not a temperature: %s", argv[1]);
		return -EINVAL;
	}

	rc = heater_set(target_mc);
	if (rc == -ERANGE) {
		shell_error(
			sh,
			"Refused: the target must be from " TEMPERATURE_FMT " to " TEMPERATURE_FMT,
			TEMPERATURE_ARG(heater_min_target()), TEMPERATURE_ARG(heater_max_target()));
	} else if (rc != 0) {
		heater_get(&state);
		shell_error(sh, "Refused: fault: %s", fault_name(state.fault));
	}

	return rc;
}

static int cmd_off(const struct shell *sh, size_t argc, char **argv)
{
	int rc;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	rc = heater_off();
	if (rc != 0) {
		shell_error(sh, "Cannot switch off: error %d", rc);
	}

	return rc;
}

static int cmd_status(const struct shell *sh, size_t argc, char **argv)
{
	struct heater_state state;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	heater_get(&state);
	shell_print(sh,
		    "on: %s, temperature: " TEMPERATURE_FMT ", target: " TEMPERATURE_FMT
		    ", reached: %s, fault: %s",
		    state.on ? "yes" : "no", TEMPERATURE_ARG(state.temperature_mc),
		    TEMPERATURE_ARG(state.target_mc), state.reached ? "yes" : "no",
		    fault_name(state.fault));

	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(heater_cmds,
			       SHELL_CMD_ARG(set, NULL,
					     "Set a target in degrees Celsius: set <temperature>",
					     cmd_set, 2, 0),
			       SHELL_CMD_ARG(off, NULL, "Switch the heater off", cmd_off, 1, 0),
			       SHELL_CMD_ARG(status, NULL, "Show the state", cmd_status, 1, 0),
			       SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(heater, &heater_cmds, "Heater", NULL);
