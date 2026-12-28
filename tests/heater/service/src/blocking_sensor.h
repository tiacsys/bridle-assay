/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdbool.h>

/* While this is true, the next measurement hangs. */
void blocking_sensor_block(bool block);
