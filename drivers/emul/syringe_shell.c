/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/* Shell commands of the emulated syringe, to see and to break the hardware. */

#include <errno.h>
#include <stdlib.h>

#include <zephyr/shell/shell.h>

#include <bridle_assay/syringe.h>

static int cmd_status(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	shell_print(sh, "volume: %d ul, overrun: %s", syringe_get_volume(),
		    syringe_overrun() ? "yes" : "no");

	return 0;
}

static int cmd_switches(const struct shell *sh, size_t argc, char **argv)
{
	int err = 0;
	long empty_at;
	long full_at;

	if (argc == 1) {
		syringe_reset_switches();
		return 0;
	}
	if (argc != 3) {
		shell_error(sh, "Give both volumes, or none");
		return -EINVAL;
	}

	empty_at = shell_strtol(argv[1], 10, &err);
	full_at = shell_strtol(argv[2], 10, &err);
	if (err != 0) {
		shell_error(sh, "Not a whole number");
		return -EINVAL;
	}
	syringe_set_switches((int32_t)empty_at, (int32_t)full_at);

	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(
	syringe_cmds,
	SHELL_CMD_ARG(status, NULL, "Show what the emulated syringe holds", cmd_status, 1, 0),
	SHELL_CMD_ARG(switches, NULL,
		      "Move the end switches: switches [<empty ul> <full ul>]. No value: reset.",
		      cmd_switches, 1, 2),
	SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(syringe, &syringe_cmds, "Emulated syringe", NULL);
