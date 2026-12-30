/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/ztest.h>

#include <bridle/rpc/rpc.h>
#include <bridle/rpc/transport.h>

#include "client.h"

/* Types of messages, see bridle/subsys/rpc/rpc.cddl */
enum {
	OPEN,
	HELLO,
	CALL,
	RESULT,
	ERROR,
	DESCRIBE,
	DESCRIPTION,
	ALIVE,
	BYE,
	EVENT,
};

/* Types of CBOR */
enum {
	CBOR_UINT,
	CBOR_NEGATIVE,
	CBOR_BYTES,
	CBOR_TEXT,
	CBOR_ARRAY,
	CBOR_MAP,
	CBOR_TAG,
	CBOR_SIMPLE,
};

#define CBOR_NULL 0xf6
#define CBOR_TRUE 0xf5

/* ---- The transport ---- */

static uint8_t answer[CONFIG_RPC_MESSAGE_SIZE];
static size_t answer_size;

static int keep_answer(struct rpc_link *link, const uint8_t *message, size_t size)
{
	ARG_UNUSED(link);

	/* A message without a question: the claim changed. */
	if (size > 1 && message[1] == EVENT) {
		return 0;
	}
	zassert_true(size <= sizeof(answer));
	memcpy(answer, message, size);
	answer_size = size;

	return 0;
}

static void close_link(struct rpc_link *link)
{
	ARG_UNUSED(link);
}

static const struct rpc_transport transport = {
	.send = keep_answer,
	.close = close_link,
};

static struct rpc_link link = {.transport = &transport};

/* ---- Messages to the device ---- */

static uint8_t message[CONFIG_RPC_MESSAGE_SIZE];
static size_t length;

static void put_bytes(const void *data, size_t size)
{
	zassert_true(length + size <= sizeof(message));
	memcpy(&message[length], data, size);
	length += size;
}

static void put_head(uint8_t type, uint64_t value)
{
	uint8_t head[9];
	int size = value < 24            ? 0
		   : value <= UINT8_MAX  ? 1
		   : value <= UINT16_MAX ? 2
		   : value <= UINT32_MAX ? 4
					 : 8;

	head[0] = type << 5 | (size == 0 ? value : 23 + (size == 8 ? 4 : size == 4 ? 3 : size));
	for (int i = 0; i < size; i++) {
		head[1 + i] = value >> (8 * (size - 1 - i));
	}
	put_bytes(head, 1 + size);
}

static void put_text(const char *text, size_t size)
{
	put_head(CBOR_TEXT, size);
	put_bytes(text, size);
}

static void put_string(const char *text)
{
	put_text(text, strlen(text));
}

static void put_double(double value)
{
	uint8_t head[9] = {0xfb};
	uint64_t bits;

	memcpy(&bits, &value, sizeof(bits));
	for (int i = 0; i < 8; i++) {
		head[1 + i] = bits >> (56 - 8 * i);
	}
	put_bytes(head, sizeof(head));
}

static void send(void)
{
	answer_size = 0;
	(void)rpc_link_receive(&link, message, length);
	zassert_true(answer_size > 0, "no answer");
}

/* ---- Messages from the device ---- */

/* Read the head of an item, and return what follows it. */
static const uint8_t *head(const uint8_t *at, uint8_t *type, uint64_t *value)
{
	uint8_t info = *at & 0x1f;
	int size = info < 24 ? 0 : 1 << (info - 24);

	*type = *at++ >> 5;
	*value = size == 0 ? info : 0;
	for (int i = 0; i < size; i++) {
		*value = *value << 8 | *at++;
	}

	return at;
}

static const uint8_t *skip(const uint8_t *at)
{
	uint8_t type;
	uint64_t value;

	at = head(at, &type, &value);
	if (type == CBOR_BYTES || type == CBOR_TEXT) {
		return at + value;
	}
	if (type == CBOR_MAP) {
		value *= 2;
	}
	if (type == CBOR_ARRAY || type == CBOR_MAP) {
		while (value-- > 0) {
			at = skip(at);
		}
	}

	return at;
}

/* Entry of a list */
static const uint8_t *entry(const uint8_t *at, uint64_t index)
{
	uint8_t type;
	uint64_t count;

	at = head(at, &type, &count);
	zassert_equal(type, CBOR_ARRAY);
	zassert_true(index < count);
	while (index-- > 0) {
		at = skip(at);
	}

	return at;
}

static uint64_t entries(const uint8_t *at)
{
	uint8_t type;
	uint64_t count;

	(void)head(at, &type, &count);

	return count;
}

/* Value of a key of a map, or NULL */
static const uint8_t *find(const uint8_t *at, const char *key)
{
	uint8_t type;
	uint64_t count;
	uint64_t size;

	at = head(at, &type, &count);
	zassert_equal(type, CBOR_MAP);
	while (count-- > 0) {
		const uint8_t *text = head(at, &type, &size);

		at = skip(at);
		if (size == strlen(key) && memcmp(text, key, size) == 0) {
			return at;
		}
		at = skip(at);
	}

	return NULL;
}

static double number(const uint8_t *at)
{
	uint8_t type;
	uint64_t value;
	uint8_t first = *at;

	(void)head(at, &type, &value);
	if (type == CBOR_UINT) {
		return (double)value;
	}
	if (type == CBOR_NEGATIVE) {
		return -1.0 - (double)value;
	}
	if (first == 0xfa) {
		uint32_t bits = (uint32_t)value;
		float single;

		memcpy(&single, &bits, sizeof(single));
		return single;
	}
	if (first == 0xfb) {
		double real;

		memcpy(&real, &value, sizeof(real));
		return real;
	}
	/* Not zassert: the compiler must know that the function ends. */
	zassert_unreachable("not a number this client knows: 0x%02x", first);
	return 0;
}

static const char *text_of(const uint8_t *at, char *buffer, size_t size)
{
	uint8_t type;
	uint64_t count;

	at = head(at, &type, &count);
	zassert_equal(type, CBOR_TEXT);
	zassert_true(count < size);
	memcpy(buffer, at, count);
	buffer[count] = '\0';

	return buffer;
}

static int message_type(void)
{
	return (int)number(entry(answer, 0));
}

/* ---- Session ---- */

static uint8_t session[32];
static size_t session_size;
static uint32_t items;
static uint32_t id;

static bool open(bool resume)
{
	const uint8_t *hello;
	const uint8_t *value;

	length = 0;
	put_head(CBOR_ARRAY, 2);
	put_head(CBOR_UINT, OPEN);
	put_head(CBOR_MAP, resume ? 3 : 2);
	put_string("version");
	put_head(CBOR_UINT, 1);
	put_string("client");
	put_string("test");
	if (resume) {
		put_string("resume");
		put_bytes(session, session_size);
	}
	send();

	zassert_equal(message_type(), HELLO);
	hello = entry(answer, 1);
	value = find(hello, "session");
	session_size = skip(value) - value;
	zassert_true(session_size <= sizeof(session));
	memcpy(session, value, session_size);
	items = (uint32_t)number(find(hello, "items"));

	return *find(hello, "resumed") == CBOR_TRUE;
}

void client_open(void)
{
	(void)open(false);
}

void client_bye(void)
{
	length = 0;
	put_head(CBOR_ARRAY, 1);
	put_head(CBOR_UINT, BYE);
	send();
	zassert_equal(message_type(), BYE);
	rpc_link_closed(&link);
	(void)open(false);
}

void client_disconnect(void)
{
	rpc_link_closed(&link);
}

bool client_resume(void)
{
	return open(true);
}

/* ---- Calls ---- */

static char reason[CONFIG_RPC_ERROR_TEXT_SIZE + 1];

/* Encode "name=value name=value" up to the end of the text or of the braces. */
static const char *put_values(const char *at)
{
	const char *scan = at;
	size_t count = 0;
	int depth = 0;

	for (; *scan != '\0' && depth >= 0; scan++) {
		depth += *scan == '{' ? 1 : *scan == '}' ? -1 : 0;
		if (depth == 0 && *scan == '=') {
			count++;
		}
	}
	put_head(CBOR_MAP, count);

	while (count-- > 0) {
		const char *equal = strchr(at, '=');
		const char *value = equal + 1;
		char *end;

		put_text(at, equal - at);
		if (*value == '{') {
			end = (char *)put_values(value + 1) + 1;
		} else if (*value == '"') {
			end = strchr(value + 1, '"');
			put_text(value + 1, end - value - 1);
			end++;
		} else {
			double real = strtod(value, &end);

			if (memchr(value, '.', end - value) != NULL) {
				put_double(real);
			} else {
				long long whole = strtoll(value, NULL, 10);

				if (whole < 0) {
					put_head(CBOR_NEGATIVE, -1 - whole);
				} else {
					put_head(CBOR_UINT, whole);
				}
			}
		}
		at = *end == ' ' ? end + 1 : end;
	}

	return at;
}

int client_call(const char *method, const char *params_format, ...)
{
	static char params[128];
	const char *dot = strchr(method, '.');
	va_list args;

	va_start(args, params_format);
	(void)vsnprintk(params, sizeof(params), params_format, args);
	va_end(args);

	length = 0;
	put_head(CBOR_ARRAY, 5);
	put_head(CBOR_UINT, CALL);
	put_head(CBOR_UINT, ++id);
	put_text(method, dot - method);
	put_string(dot + 1);
	(void)put_values(params);
	send();

	if (message_type() == RESULT) {
		return 0;
	}
	zassert_equal(message_type(), ERROR);
	(void)text_of(entry(answer, 3), reason, sizeof(reason));

	return (int)number(entry(answer, 2));
}

static const uint8_t *field(const char *name)
{
	const uint8_t *value;

	zassert_equal(message_type(), RESULT);
	value = find(entry(answer, 2), name);
	zassert_not_null(value, "no field %s", name);

	return value;
}

double result_number(const char *name)
{
	return number(field(name));
}

bool result_bool(const char *name)
{
	return *field(name) == CBOR_TRUE;
}

bool result_is_null(const char *name)
{
	return *field(name) == CBOR_NULL;
}

const char *result_text(const char *name)
{
	static char texts[4][64];
	static int next;

	next = (next + 1) % ARRAY_SIZE(texts);

	return text_of(field(name), texts[next], sizeof(texts[0]));
}

const char *error_reason(void)
{
	return reason;
}

/* ---- Description ---- */

uint32_t client_items(void)
{
	return items;
}

static uint8_t item[CONFIG_RPC_MESSAGE_SIZE];

void client_describe(uint32_t index, struct described *described)
{
	uint8_t type;
	uint64_t size;
	const uint8_t *content;
	const uint8_t *name;

	length = 0;
	put_head(CBOR_ARRAY, 3);
	put_head(CBOR_UINT, DESCRIBE);
	put_head(CBOR_UINT, ++id);
	put_head(CBOR_UINT, index);
	send();

	zassert_equal(message_type(), DESCRIPTION, "item %u does not fit", index);
	content = head(entry(answer, 2), &type, &size);
	zassert_equal(type, CBOR_BYTES);
	memcpy(item, content, size);

	name = find(item, "method");
	if (name != NULL) {
		(void)text_of(find(item, "access"), described->access, sizeof(described->access));
	} else {
		name = find(item, "group");
		strcpy(described->access, "group");
	}
	(void)text_of(name, described->name, sizeof(described->name));
}

double described_limit(const char *param, const char *which)
{
	const uint8_t *params = find(item, "params");
	char name[32];

	for (uint64_t i = 0; i < entries(params); i++) {
		const uint8_t *described = entry(params, i);

		if (strcmp(text_of(find(described, "name"), name, sizeof(name)), param) == 0) {
			return number(find(described, which));
		}
	}
	zassert_unreachable("no parameter %s", param);

	return 0;
}
