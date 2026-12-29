/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/* Only the interface, so that the tests compile. */

#include <errno.h>

#include <bridle_assay/measure.h>

ZBUS_CHAN_DEFINE(measure_chan, struct measure_state, NULL, NULL, ZBUS_OBSERVERS_EMPTY,
		 ZBUS_MSG_INIT(0));
ZBUS_CHAN_DEFINE(measure_block_chan, struct measure_block, NULL, NULL, ZBUS_OBSERVERS_EMPTY,
		 ZBUS_MSG_INIT(0));

size_t measure_channels(void)
{
	return 0;
}

const char *measure_channel_name(size_t channel)
{
	ARG_UNUSED(channel);

	return NULL;
}

int measure_start(uint32_t duration_ms, uint32_t *recording)
{
	ARG_UNUSED(duration_ms);
	ARG_UNUSED(recording);

	return -ENOSYS;
}

void measure_stop(void)
{
}

enum measure_result measure_recording_result(uint32_t recording, uint32_t *missed)
{
	ARG_UNUSED(recording);
	ARG_UNUSED(missed);

	return MEASURE_UNKNOWN;
}

int measure_value(size_t channel, int32_t *millivolt)
{
	ARG_UNUSED(channel);
	ARG_UNUSED(millivolt);

	return -ENOSYS;
}

void measure_get(struct measure_state *state)
{
	*state = (struct measure_state){0};
}
