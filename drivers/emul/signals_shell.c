/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/* Shell commands of the emulated signals. They are not commands of the service. */

#include <errno.h>

#include <zephyr/shell/shell.h>

#include <bridle_assay/signals.h>

static int cmd_fluid(const struct shell *sh, size_t argc, char **argv)
{
	unsigned long percent;
	int err = 0;

	ARG_UNUSED(argc);

	percent = shell_strtoul(argv[1], 10, &err);
	if (err != 0 || percent > 100) {
		shell_error(sh, "Give a whole number from 0 to 100");
		return -EINVAL;
	}
	signals_set_fluid((uint8_t)percent);

	return 0;
}

static int cmd_fail(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(sh);
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	signals_fail_adc(true);

	return 0;
}

static int cmd_ok(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(sh);
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	signals_fail_adc(false);

	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(adc_cmds,
			       SHELL_CMD_ARG(fail, NULL, "Make the ADC fail", cmd_fail, 1, 0),
			       SHELL_CMD_ARG(ok, NULL, "Repair the ADC", cmd_ok, 1, 0),
			       SHELL_SUBCMD_SET_END);

SHELL_STATIC_SUBCMD_SET_CREATE(
	signals_cmds, SHELL_CMD(adc, &adc_cmds, "Emulated ADC", NULL),
	SHELL_CMD_ARG(fluid, NULL, "Set how much fluid is at the detector: fluid <percent>",
		      cmd_fluid, 2, 0),
	SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(signals, &signals_cmds, "Emulated analog signals", NULL);
