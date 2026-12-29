/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/ztest.h>

#include <bridle/telemetry/telemetry.h>
#include <telemetry_decode.h>

#include "reader.h"

struct samples temperatures = {.group = "heater"};
struct samples volumes = {.group = "pump"};
struct change changes[200];
size_t change_count;
uint32_t lost;

static struct telemetry_reader reader;
static uint8_t buffer[CONFIG_TELEMETRY_MESSAGE_SIZE];
static struct message_r message;
static uint32_t temperature_group;

static void copy(char *to, size_t size, const struct zcbor_string *from)
{
	size_t length = MIN(size - 1, from->len);

	memcpy(to, from->value, length);
	to[length] = '\0';
}

static void add_event(const struct event *event)
{
	struct change *change = &changes[change_count];

	zassert_true(change_count < ARRAY_SIZE(changes));
	change_count++;
	change->at = event->event_at;
	copy(change->source, sizeof(change->source), &event->event_source);
	copy(change->kind, sizeof(change->kind), &event->event_kind);
	switch (event->event_value_choice) {
	case event_value_tstr_c:
		copy(change->value, sizeof(change->value), &event->event_value_tstr);
		break;
	case event_value_float32_c:
		snprintf(change->value, sizeof(change->value), "%d m",
			 (int)(event->event_value_float32 * 1000.0f + 0.5f));
		break;
	case event_value_bool_c:
		strcpy(change->value, event->event_value_bool ? "true" : "false");
		break;
	default:
		strcpy(change->value, "null");
		break;
	}
}

static void add_block(const struct block *block)
{
	bool heater = block->block_group == temperature_group;
	struct samples *samples = heater ? &temperatures : &volumes;
	size_t size = heater ? 2 * sizeof(int32_t) : sizeof(int32_t);

	zassert_equal(block->block_data.len % size, 0);
	for (size_t i = 0; i < block->block_data.len / size; i++) {
		struct sample *sample = &samples->list[samples->count];

		zassert_true(samples->count < ARRAY_SIZE(samples->list));
		samples->count++;
		sample->at = block->block_at + i * block->block_period;
		memcpy(&sample->value, &block->block_data.value[i * size], sizeof(int32_t));
		if (heater) {
			memcpy(&sample->element,
			       &block->block_data.value[i * size + sizeof(int32_t)],
			       sizeof(int32_t));
		}
	}
}

static bool read_one(k_timeout_t timeout)
{
	int size = telemetry_read(&reader, buffer, sizeof(buffer), timeout);

	if (size == -EAGAIN) {
		return false;
	}
	zassert_true(size > 0, "error %d", size);
	zassert_ok(cbor_decode_message(buffer, size, &message, NULL));
	switch (message.message_choice) {
	case message_hello_m_c:
		for (size_t i = 0; i < message.message_hello_m.map_states_event_m_count; i++) {
			add_event(&message.message_hello_m.map_states_event_m[i]);
		}
		for (size_t i = 0; i < message.message_hello_m.map_groups_group_info_m_count; i++) {
			const struct zcbor_string *name =
				&message.message_hello_m.map_groups_group_info_m[i].group_info_name;

			if (name->len == strlen(temperatures.group) &&
			    memcmp(name->value, temperatures.group, name->len) == 0) {
				temperature_group = i;
			}
		}
		break;
	case message_block_m_c:
		add_block(&message.message_block_m);
		break;
	case message_event_m_c:
		add_event(&message.message_event_m);
		break;
	case message_lost_m_c:
		lost += message.message_lost_m.lost_count;
		break;
	}

	return true;
}

void reader_open(void)
{
	temperatures.count = 0;
	volumes.count = 0;
	change_count = 0;
	lost = 0;
	zassert_ok(telemetry_open(&reader));
	zassert_true(read_one(K_NO_WAIT));
}

void reader_close(void)
{
	telemetry_close(&reader);
}

void reader_run(int32_t ms)
{
	k_timepoint_t end = sys_timepoint_calc(K_MSEC(ms));

	while (read_one(sys_timepoint_timeout(end))) {
	}
}

const struct change *find_change(const char *source, const char *kind, const char *value,
				 uint64_t after)
{
	for (size_t i = 0; i < change_count; i++) {
		if (changes[i].at >= after && strcmp(changes[i].source, source) == 0 &&
		    strcmp(changes[i].kind, kind) == 0 && strcmp(changes[i].value, value) == 0) {
			return &changes[i];
		}
	}

	return NULL;
}
