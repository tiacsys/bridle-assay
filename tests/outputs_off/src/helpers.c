/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/* What both test programs need: the reset of the hardware, and the broken drivers. */

#include <errno.h>

#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/stepper/stepper_ctrl.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/ztest.h>

#include <bridle/script/script.h>

#include <bridle_assay/heater.h>
#include <bridle_assay/heater_plant.h>
#include <bridle_assay/pump.h>

#include "app_test.h"

/* The module that the application declares. */
LOG_MODULE_REGISTER(bridle_assay, CONFIG_BRIDLE_ASSAY_LOG_LEVEL);

static K_SEM_DEFINE(aborted, 0, 1);

static void on_ended(const struct script_report *report)
{
	ARG_UNUSED(report);

	k_sem_give(&aborted);
}

/* The name sorts after the listener of the application. */
SCRIPT_LISTENER_DEFINE(test_reset, NULL, on_ended);

void wait_for_pump(void)
{
	struct pump_state state;

	for (;;) {
		pump_get(&state);
		if (state.activity == PUMP_IDLE) {
			return;
		}
		k_msleep(10);
	}
}

/* The pump knows its position after this, and the syringe is empty. */
static void home(void)
{
	zassert_ok(pump_home(NULL));
	wait_for_pump();
}

bool pin_broken;
bool stop_broken;

/* Take the place of the drivers in the heater and the pump. */
int test_pin_set_dt(const struct gpio_dt_spec *spec, int value)
{
	return pin_broken ? -EIO : gpio_pin_set_dt(spec, value);
}

int test_stepper_stop(const struct device *dev)
{
	return stop_broken ? -EIO : stepper_ctrl_stop(dev);
}

void reset_hardware(void)
{
	k_sem_reset(&aborted);
	if (script_abort() == 0) {
		(void)k_sem_take(&aborted, K_SECONDS(10));
	}
	pin_broken = false;
	stop_broken = false;
	heater_off();
	pump_stop();
	home();
	heater_plant_set_temperature(20000);
	k_msleep(250);
}
