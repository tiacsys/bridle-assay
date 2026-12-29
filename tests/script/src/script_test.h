/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/* Run a script and look at its end, see heater.c. */

#ifndef SCRIPT_TEST_H_
#define SCRIPT_TEST_H_

#include <stdint.h>

#include <bridle/script/script.h>

/* The last line that the script printed. */
extern char output[64];

void start(const char *text);
void expect_end(enum script_result expected, int32_t timeout_ms);
void expect_error(const char *text, const char *expected);
/* Abort a script that still runs. */
void abort_script(void);

#endif /* SCRIPT_TEST_H_ */
