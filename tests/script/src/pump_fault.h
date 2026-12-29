/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/* Only for the pump: the test can make the stepper controller fail. */

#include <zephyr/drivers/stepper/stepper_ctrl.h>

int test_stepper_stop(const struct device *dev);

#define stepper_ctrl_stop test_stepper_stop
