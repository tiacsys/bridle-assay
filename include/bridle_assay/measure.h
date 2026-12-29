/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Measuring system function
 */

#ifndef BRIDLE_ASSAY_MEASURE_H_
#define BRIDLE_ASSAY_MEASURE_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <zephyr/zbus/zbus.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @defgroup bridle_assay_measure Measuring
 * @brief The system function "measure"
 *
 * The service samples all channels together, all the time. Thus, the values and
 * the fluid detector are always current. A recording gives the samples to the
 * listeners of ::measure_block_chan. The functions do not block.
 *
 * Values are in millivolts. Times are in microseconds since the start of the
 * device, with an error of at most 1 ms.
 * @{
 */

/** Highest number of channels. */
#define MEASURE_MAX_CHANNELS 4

/** Longest recording, in milliseconds. */
#define MEASURE_MAX_DURATION_MS (24 * 60 * 60 * 1000)

/** What the service does. */
enum measure_activity {
	/** No recording runs. */
	MEASURE_IDLE,
	/** A recording runs. */
	MEASURE_RECORDING,
};

/** Why the values are not current. */
enum measure_fault {
	/** No fault. */
	MEASURE_FAULT_NONE,
	/** The ADC gave no values for 10 periods. The fault ends with the next ones. */
	MEASURE_FAULT_ADC,
	/** The ADC was not ready at start, or its settings are wrong. This fault stays. */
	MEASURE_FAULT_DEVICE,
};

/** How a recording ended. */
enum measure_result {
	/** The recording did not end yet. */
	MEASURE_RUNNING,
	/** The recording ran to its end. Samples can be missing. */
	MEASURE_FINISHED,
	/** measure_stop() ended the recording. */
	MEASURE_STOPPED,
	/** A fault ended the recording. */
	MEASURE_FAILED,
	/** No result: the number is not one of the last recordings. */
	MEASURE_UNKNOWN,
};

/** State of the measuring service. */
struct measure_state {
	/** The current activity. */
	enum measure_activity activity;
	/** Current fault. With a fault, @c fluid is the last known state. */
	enum measure_fault fault;
	/** The detector sees fluid. */
	bool fluid;
	/** Time of the sample that changed @c fluid. 0: no change since start. */
	uint64_t fluid_us;
	/** Number of the last accepted recording, from 1. */
	uint32_t recording;
	/** Number of the last recording that ended. */
	uint32_t ended;
	/** How the recording @c ended ended. */
	enum measure_result result;
	/** Samples of the last recording so far. All channels count as one. */
	uint32_t samples;
	/** Samples that this recording should have, but that were late or failed. */
	uint32_t missed;
	/** Samples of this recording that a slow listener did not get. */
	uint32_t lost;
};

/**
 * @brief Samples of a recording without a gap
 *
 * The time of sample n is @c time_us + n * @c period_us. A missing or a late
 * sample starts a new block. Then @c first or @c time_us does not continue the
 * last block.
 */
struct measure_block {
	/** Time of the first sample. */
	uint64_t time_us;
	/** Time between two samples. */
	uint32_t period_us;
	/** Number of the recording. */
	uint32_t recording;
	/** Place of the first sample in the recording, from 0. Missing ones count. */
	uint32_t first;
	/** Number of samples in the block. */
	uint8_t samples;
	/** Number of channels in each sample. */
	uint8_t channels;
	/** Millivolts. Channel c of sample n is at n * @c channels + c. */
	int16_t values[CONFIG_BRIDLE_ASSAY_MEASURE_BLOCK_SAMPLES * MEASURE_MAX_CHANNELS];
};

/**
 * @brief Channel with the state, type struct measure_state
 *
 * A separate thread of low priority publishes the newest state after a change.
 * Thus, a message comes after the change, and states in between can be missing.
 * A change of @c samples alone gives no message. To read the state, use
 * measure_get().
 *
 * At most the blocks that wait in the queue go out before a state. So a listener
 * of ::measure_block_chan that is slow also delays the messages of this channel.
 *
 * A listener runs on this thread. It may call the functions of this service. A
 * listener that blocks delays the later messages, but not the sampling.
 */
ZBUS_CHAN_DECLARE(measure_chan);

/**
 * @brief Channel with the samples of a recording, type struct measure_block
 *
 * The same thread publishes each block once, in order. The last block of a
 * recording comes before the state that says that the recording ended. If a
 * listener blocks too long, blocks are dropped and counted in
 * measure_state::lost.
 */
ZBUS_CHAN_DECLARE(measure_block_chan);

/** @brief Number of channels, from devicetree */
size_t measure_channels(void);

/**
 * @brief Name of a channel, from devicetree
 *
 * @param channel Number of the channel, from 0.
 * @return The name, or NULL if there is no such channel.
 */
const char *measure_channel_name(size_t channel);

/**
 * @brief Start a recording
 *
 * It ends on its own. To wait for the end, call measure_recording_result() until
 * the result is not ::MEASURE_RUNNING.
 *
 * @param duration_ms Duration, from one sampling period to
 *                    ::MEASURE_MAX_DURATION_MS. A part of a period counts as a
 *                    whole one.
 * @param[out] recording Number of this recording, or NULL.
 *
 * @retval 0 The recording started.
 * @retval -EINVAL The duration is out of range.
 * @retval -EBUSY A recording runs.
 * @retval -EIO The ADC gives no samples.
 * @retval -ENODEV The ADC was not ready at start.
 */
int measure_start(uint32_t duration_ms, uint32_t *recording);

/** @brief Stop the recording, if one runs */
void measure_stop(void);

/**
 * @brief How a recording ended
 *
 * The service remembers 8 recordings, and a running one is one of them.
 *
 * @param recording Number from measure_start().
 * @param[out] missed Samples that are missing in this recording so far, or NULL.
 *                    Not set if the result is ::MEASURE_UNKNOWN.
 */
enum measure_result measure_recording_result(uint32_t recording, uint32_t *missed);

/**
 * @brief Read the newest value of a channel
 *
 * @param channel Number of the channel, from 0.
 * @param[out] millivolt The value.
 *
 * @retval 0 Success.
 * @retval -EINVAL There is no such channel.
 * @retval -EIO The service has a fault, so the value is not current.
 */
int measure_value(size_t channel, int32_t *millivolt);

/**
 * @brief Read the state
 *
 * @param[out] state Copy of the current state.
 */
void measure_get(struct measure_state *state);

/** @} */

#ifdef __cplusplus
}
#endif

#endif /* BRIDLE_ASSAY_MEASURE_H_ */
