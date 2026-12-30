/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * A program on a PC, as small as possible. It gives its messages to the RPC
 * service in the same firmware. Thus, the tests need no network and do not
 * depend on the speed of the PC.
 */

#ifndef TESTS_RPC_CLIENT_H_
#define TESTS_RPC_CLIENT_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The error codes of an answer are enum rpc_error, and 0 is a result. */

/* Open a new session. The old one, if there is one, ends as lost. */
void client_open(void);

/* Say goodbye, and open a new session. */
void client_bye(void);

/* The connection breaks. The session continues for some time. */
void client_disconnect(void);

/* Come back to the session. Return false if it is over. */
bool client_resume(void);

/*
 * Call a method. The parameters are a list of "name=value", separated by spaces:
 * a number, a text in quotes, or names and values in braces. Return the error code.
 */
int client_call(const char *method, const char *params_format, ...);

/* A value of the last result */
double result_number(const char *name);
bool result_bool(const char *name);
bool result_is_null(const char *name);
/* Valid until the next message */
const char *result_text(const char *name);

/* The reason of the last error */
const char *error_reason(void);

/* The description: number of items, and one of them */
uint32_t client_items(void);

struct described {
	char name[32];
	/* "group" for a group */
	char access[10];
};

/* Read an item of the description. */
void client_describe(uint32_t index, struct described *item);

/* A limit of a parameter of the method that client_describe() read last */
double described_limit(const char *param, const char *which);

#endif /* TESTS_RPC_CLIENT_H_ */
