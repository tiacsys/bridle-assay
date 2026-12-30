/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/* Shell commands of the emulated tube: what a person does at the device. */

#include <errno.h>
#include <stdbool.h>

#include <zephyr/shell/shell.h>

#include <bridle_assay/pump.h>
#include <bridle_assay/tube.h>

#define MAX_VOLUME 1000000

static bool pump_moves(void)
{
#ifdef CONFIG_BRIDLE_ASSAY_PUMP
	struct pump_state state;

	pump_get(&state);

	return state.activity != PUMP_IDLE;
#else
	return false;
#endif
}

static int cmd_new(const struct shell *sh, size_t argc, char **argv)
{
	unsigned long volume = 0;
	int err = 0;

	if (argc > 1) {
		volume = shell_strtoul(argv[1], 10, &err);
		if (err != 0 || volume < 1 || volume > MAX_VOLUME) {
			shell_error(sh, "Give a whole number from 1 to %d", MAX_VOLUME);
			return -EINVAL;
		}
	}
	tube_insert((uint32_t)volume);
	if (pump_moves()) {
		shell_warn(sh, "The pump moves. What it pushes goes into the new tube.");
	}

	return 0;
}

static int cmd_status(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	shell_print(sh, "holds: %u ul, volume up to the detector: %u ul", tube_content(),
		    tube_volume());

	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(
	tube_cmds,
	SHELL_CMD_ARG(new, NULL, "Insert a new, empty tube: new [<ul up to the detector>]", cmd_new,
		      1, 1),
	SHELL_CMD_ARG(status, NULL, "Show what the tube holds", cmd_status, 1, 0),
	SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(tube, &tube_cmds, "Emulated tube", NULL);
