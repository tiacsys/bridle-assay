/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/* Reads the telemetry, and keeps all samples and events in arrays. */

#ifndef TESTS_TELEMETRY_READER_H_
#define TESTS_TELEMETRY_READER_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MS 1000ULL

struct sample {
	uint64_t at;
	int32_t value;
	int32_t element; /* Only for the heater: 1 if the element has power */
};

struct samples {
	const char *group;
	size_t count;
	struct sample list[4096];
};

/* The analog signals: one value in millivolts for each channel */
struct signals {
	size_t channels;
	char names[4][16];
	char units[4][8];
	uint64_t period_us;
	/* The number of messages with samples */
	size_t blocks;
	size_t count;
	struct {
		uint64_t at;
		int16_t values[4];
	} list[1024];
};

struct change {
	uint64_t at;
	char source[16];
	char kind[16];
	/* The value as a text: null, true, 37000 m (for 37.0), heating */
	char value[32];
};

extern struct samples temperatures;
extern struct samples volumes;
extern struct signals signals;
extern struct change changes[200];
extern size_t change_count;
extern uint32_t lost;

/* Open the reader and forget everything from before. */
void reader_open(void);
void reader_close(void);

/* Read for some time. */
void reader_run(int32_t ms);

/* The first change to this value at or after a time, or NULL */
const struct change *find_change(const char *source, const char *kind, const char *value,
				 uint64_t after);

#endif /* TESTS_TELEMETRY_READER_H_ */
