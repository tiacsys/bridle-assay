/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/* What the test files share, see main.c. */

#ifndef APP_TEST_H_
#define APP_TEST_H_

/* Heater and pump off, the syringe empty, no script. */
void reset_hardware(void);

/* Wait until the pump stands. */
void wait_for_pump(void);

#endif /* APP_TEST_H_ */
