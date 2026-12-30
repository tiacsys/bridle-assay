/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/* What the test files share, see main.c. */

#ifndef APP_TEST_H_
#define APP_TEST_H_

#include <stdbool.h>
#include <stdint.h>

#include <bridle/script/script.h>

/* Heater and pump off, the syringe empty, no script. */
void reset_hardware(void);

/* The heater cannot switch its element, or the pump cannot stop its motor. */
extern bool pin_broken;
extern bool stop_broken;

/* Wait until the pump stands. */
void wait_for_pump(void);

/* Run a script to its end. It can take two minutes. */
void run_script(const char *text, enum script_result expected);

/* The error message of the last script contains this text. */
void expect_message(const char *expected);

/* What the tube held when the script printed "fluid detected". */
extern uint32_t content_at_detection;

#endif /* APP_TEST_H_ */
