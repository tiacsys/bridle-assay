/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/* Shell commands of the emulation. They are not commands of the heater. */

#include <zephyr/shell/shell.h>

#include <bridle_assay/heater_plant.h>

static int cmd_fail(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(sh);
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	heater_plant_fail_sensor(true);

	return 0;
}

static int cmd_ok(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(sh);
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	heater_plant_fail_sensor(false);

	return 0;
}

static int cmd_status(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	shell_print(sh, "element: %s, temperature: %d millicelsius",
		    heater_plant_element_is_on() ? "on" : "off", heater_plant_get_temperature());

	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(sensor_cmds,
			       SHELL_CMD_ARG(fail, NULL, "Make the sensor fail", cmd_fail, 1, 0),
			       SHELL_CMD_ARG(ok, NULL, "Repair the sensor", cmd_ok, 1, 0),
			       SHELL_SUBCMD_SET_END);

SHELL_STATIC_SUBCMD_SET_CREATE(plant_cmds, SHELL_CMD(sensor, &sensor_cmds, "Emulated sensor", NULL),
			       SHELL_CMD_ARG(status, NULL, "Show what the hardware does",
					     cmd_status, 1, 0),
			       SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(heater_plant, &plant_cmds, "Emulated heater hardware", NULL);
