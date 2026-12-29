/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/* Only for the heater: the test can make the GPIO driver fail. */

#include <zephyr/drivers/gpio.h>

int test_pin_set_dt(const struct gpio_dt_spec *spec, int value);

#define gpio_pin_set_dt test_pin_set_dt
