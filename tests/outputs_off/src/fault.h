/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/* Only for the heater and the pump: the test can make their drivers fail. */

#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/stepper/stepper_ctrl.h>

int test_pin_set_dt(const struct gpio_dt_spec *spec, int value);
int test_stepper_stop(const struct device *dev);

#define gpio_pin_set_dt   test_pin_set_dt
#define stepper_ctrl_stop test_stepper_stop
