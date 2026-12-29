/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

#define DT_DRV_COMPAT tiac_assay_measure

#include <errno.h>
#include <string.h>

#include <zephyr/drivers/adc.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <bridle_assay/measure.h>

#include "measure_observer.h"

LOG_MODULE_REGISTER(measure, CONFIG_BRIDLE_ASSAY_MEASURE_LOG_LEVEL);

BUILD_ASSERT(DT_NUM_INST_STATUS_OKAY(DT_DRV_COMPAT) == 1, "one measuring service is possible");

#define CHANNELS      DT_INST_PROP_LEN(0, io_channels)
#define FLUID_CHANNEL DT_INST_PROP(0, fluid_channel)
#define FLUID_ON      DT_INST_PROP(0, fluid_on_millivolt)
#define FLUID_OFF     DT_INST_PROP(0, fluid_off_millivolt)

#define PERIOD_US (CONFIG_BRIDLE_ASSAY_MEASURE_PERIOD_MS * USEC_PER_MSEC)

/* The largest error of a time stamp. */
#define PRECISION_US 1000

/* Without a good sample for this time, the values are not current. */
#define STALE_US (10 * PERIOD_US)

/* During a fault of the ADC, how many periods until the next try: 1 s. */
#define RETRY DIV_ROUND_UP(USEC_PER_SEC, PERIOD_US)

/* How many results of recordings the service remembers. */
#define HISTORY 8

#define SPEC(node, prop, idx) ADC_DT_SPEC_GET_BY_IDX(node, idx),
#define SAME_ADC(node, prop, idx)                                                                  \
	BUILD_ASSERT(DT_SAME_NODE(DT_IO_CHANNELS_CTLR_BY_IDX(node, idx),                           \
				  DT_IO_CHANNELS_CTLR_BY_IDX(node, 0)),                            \
		     "all channels must belong to the same ADC");

BUILD_ASSERT(CHANNELS <= MEASURE_MAX_CHANNELS, "too many channels");
BUILD_ASSERT(CHANNELS == DT_INST_PROP_LEN(0, io_channel_names), "each channel needs a name");
BUILD_ASSERT(FLUID_CHANNEL >= 0 && FLUID_CHANNEL < CHANNELS);
BUILD_ASSERT(FLUID_ON <= INT16_MAX && FLUID_OFF >= INT16_MIN, "no value reaches the threshold");
BUILD_ASSERT(FLUID_OFF < FLUID_ON, "the threshold for \"no fluid\" must be the lower one");
BUILD_ASSERT(CONFIG_SYS_CLOCK_TICKS_PER_SEC >= 1000, "a tick must be 1 ms or less");
DT_INST_FOREACH_PROP_ELEM(0, io_channels, SAME_ADC)

static const struct adc_dt_spec channels[] = {DT_INST_FOREACH_PROP_ELEM(0, io_channels, SPEC)};
static const char *const names[] = DT_INST_PROP(0, io_channel_names);

/*
 * The lock protects the variables below. Nothing blocks while a thread holds it,
 * so an aborted caller cannot keep it.
 */
static struct k_spinlock lock;
/* No values before the first sample. */
static struct measure_state state = {.fault = MEASURE_FAULT_ADC};
static int16_t values[CHANNELS];
static uint64_t last_answer_us;

static uint32_t length;   /* Samples that the recording must have. */
static uint32_t position; /* Place of the next sample in the recording. */
static uint64_t first;    /* Sampling time of place 0, in periods since the start. */
static struct measure_block block;
static struct {
	uint32_t missed;
	uint8_t result;
} results[HISTORY];

/* Between the sampling and the publisher, which can be slow. */
K_MSGQ_DEFINE(blocks, sizeof(struct measure_block), CONFIG_BRIDLE_ASSAY_MEASURE_BLOCK_QUEUE, 8);

static K_SEM_DEFINE(change, 0, 1); /* Wakes the publisher thread. */

ZBUS_CHAN_DEFINE(measure_chan, struct measure_state, NULL, NULL, ZBUS_OBSERVERS_EMPTY,
		 ZBUS_MSG_INIT(0));
ZBUS_CHAN_DEFINE(measure_block_chan, struct measure_block, NULL, NULL, ZBUS_OBSERVERS_EMPTY,
		 ZBUS_MSG_INIT(0));

static uint64_t now_us(void)
{
	return k_ticks_to_us_floor64(k_uptime_ticks());
}

/* Call with the lock. */
static void send_block(void)
{
	if (block.samples > 0 && k_msgq_put(&blocks, &block, K_NO_WAIT) != 0) {
		state.lost += block.samples;
	}
	block.samples = 0;
}

/* Call with the lock. */
static void end_recording(enum measure_result result)
{
	send_block();
	state.activity = MEASURE_IDLE;
	state.ended = state.recording;
	state.result = result;
	results[state.recording % HISTORY].result = result;
	results[state.recording % HISTORY].missed = state.missed;
	measure_observe_state(now_us(), &state);
}

/* Call with the lock. */
static void adc_failed(void)
{
	state.fault = MEASURE_FAULT_ADC;
	if (state.activity == MEASURE_RECORDING) {
		end_recording(MEASURE_FAILED);
	} else {
		measure_observe_state(now_us(), &state);
	}
}

/*
 * Call with the lock. One bad sample is only a missing one. Also called by other
 * threads: an ADC that never answers stops the sampling thread.
 */
static void look_for_samples(void)
{
	if (state.fault == MEASURE_FAULT_NONE && now_us() - last_answer_us > STALE_US) {
		adc_failed();
	}
}

/* Call with the lock. Two thresholds, so that noise cannot switch back. */
static bool detect_fluid(uint64_t time_us)
{
	int16_t value = values[FLUID_CHANNEL];

	if (state.fluid ? value <= FLUID_OFF : value >= FLUID_ON) {
		state.fluid = !state.fluid;
		state.fluid_us = time_us;
		return true;
	}

	return false;
}

/* Call with the lock. */
static void add_to_block(uint64_t time_us)
{
	int64_t error_us;

	if (block.samples > 0) {
		error_us = (int64_t)(time_us - block.time_us) - (int64_t)block.samples * PERIOD_US;
		if (block.first + block.samples != position || error_us > PRECISION_US ||
		    error_us < -PRECISION_US) {
			send_block();
		}
	}
	if (block.samples == 0) {
		block.time_us = time_us;
		block.period_us = PERIOD_US;
		block.recording = state.recording;
		block.first = position;
		block.channels = CHANNELS;
	}
	memcpy(&block.values[block.samples * CHANNELS], values, sizeof(values));
	block.samples++;
	state.samples++;
	if (block.samples == CONFIG_BRIDLE_ASSAY_MEASURE_BLOCK_SAMPLES) {
		send_block();
	}
}

/*
 * Call with the lock. @a sample is NULL if the ADC gave none. If its time is not
 * exact, it is missing in the recording. But it shows that the ADC works, and it
 * is new enough for the values and the detector.
 */
static void take(uint64_t time_us, const int16_t *sample, bool exact)
{
	uint64_t current = time_us / PERIOD_US;
	uint32_t skipped;
	bool repaired;

	if (sample != NULL) {
		memcpy(values, sample, sizeof(values));
		last_answer_us = time_us;
		/* The observer gets exact times only. */
		if (exact) {
			measure_observe_sample(time_us, values);
		}
		repaired = state.fault != MEASURE_FAULT_NONE;
		state.fault = MEASURE_FAULT_NONE;
		if (detect_fluid(time_us) || repaired) {
			measure_observe_state(time_us, &state);
		}
	}

	/* The recording begins with the first sampling time after the command. */
	if (state.activity != MEASURE_RECORDING || current < first) {
		return;
	}

	/* Sampling times that passed without this thread. */
	skipped = (uint32_t)MIN(current - first, length) - position;
	position += skipped;
	state.missed += skipped;
	if (position < length) {
		if (sample != NULL && exact) {
			add_to_block(time_us);
		} else {
			state.missed++;
		}
		position++;
	}
	if (position == length) {
		end_recording(MEASURE_FINISHED);
	}
}

/* Read all channels with one call, so that the ADC samples them together. */
static int read_adc(int16_t *sample)
{
	uint16_t raw[CHANNELS];
	struct adc_sequence sequence = {
		.buffer = raw,
		.buffer_size = sizeof(raw),
		.resolution = channels[0].resolution,
		.oversampling = channels[0].oversampling,
	};
	int rc;

	ARRAY_FOR_EACH(channels, i) {
		sequence.channels |= BIT(channels[i].channel_id);
	}

	rc = adc_read(channels[0].dev, &sequence);
	if (rc != 0) {
		return rc;
	}

	ARRAY_FOR_EACH(channels, i) {
		/* The ADC sorts the results by the number of the channel. */
		uint32_t before = sequence.channels & BIT_MASK(channels[i].channel_id);
		uint16_t value = raw[POPCOUNT(before)];
		int32_t millivolt = channels[i].channel_cfg.differential ? (int16_t)value : value;

		rc = adc_raw_to_millivolts_dt(&channels[i], &millivolt);
		if (rc != 0) {
			return rc;
		}
		sample[i] = (int16_t)CLAMP(millivolt, INT16_MIN, INT16_MAX);
	}

	return 0;
}

static void sample_channels(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	while (true) {
		int16_t sample[CHANNELS];
		uint64_t time_us = now_us();
		/* The sampling times are the multiples of the period, so nothing adds up. */
		uint64_t next = time_us / PERIOD_US + 1;
		uint64_t duration_us;
		int rc;

		rc = read_adc(sample);
		duration_us = now_us() - time_us;

		K_SPINLOCK(&lock) {
			/* After a slow read, nobody knows when the ADC took the sample. */
			take(time_us, rc == 0 && duration_us <= STALE_US ? sample : NULL,
			     duration_us <= PRECISION_US);
			look_for_samples();
			/* Only errors for a long time make the tries rare, not a slow read. */
			if (rc != 0 && now_us() - last_answer_us > STALE_US) {
				next += RETRY - 1;
			}
		}
		k_sem_give(&change);

		k_sleep(K_TIMEOUT_ABS_TICKS(k_us_to_ticks_ceil64(next * PERIOD_US)));
	}
}

size_t measure_channels(void)
{
	return CHANNELS;
}

const char *measure_channel_name(size_t channel)
{
	return channel < CHANNELS ? names[channel] : NULL;
}

int measure_start(uint32_t duration_ms, uint32_t *recording)
{
	uint64_t now;
	int rc = 0;

	if (duration_ms < CONFIG_BRIDLE_ASSAY_MEASURE_PERIOD_MS ||
	    duration_ms > MEASURE_MAX_DURATION_MS) {
		return -EINVAL;
	}

	K_SPINLOCK(&lock) {
		look_for_samples();
		if (state.fault == MEASURE_FAULT_DEVICE) {
			rc = -ENODEV;
		} else if (state.activity != MEASURE_IDLE) {
			rc = -EBUSY;
		} else if (state.fault != MEASURE_FAULT_NONE) {
			rc = -EIO;
		} else {
			state.recording++;
			/* The number 0 is never a recording. */
			if (state.recording == 0) {
				state.recording++;
			}
			state.activity = MEASURE_RECORDING;
			state.samples = 0;
			state.missed = 0;
			state.lost = 0;
			position = 0;
			/* One time for both, so that no sample comes before the start. */
			now = now_us();
			first = now / PERIOD_US + 1;
			measure_observe_state(now, &state);
			length = DIV_ROUND_UP(duration_ms, CONFIG_BRIDLE_ASSAY_MEASURE_PERIOD_MS);
			if (recording != NULL) {
				*recording = state.recording;
			}
		}
	}

	k_sem_give(&change);

	return rc;
}

void measure_stop(void)
{
	K_SPINLOCK(&lock) {
		if (state.activity == MEASURE_RECORDING) {
			end_recording(MEASURE_STOPPED);
		}
	}

	k_sem_give(&change);
}

enum measure_result measure_recording_result(uint32_t recording, uint32_t *missed)
{
	enum measure_result result = MEASURE_UNKNOWN;

	K_SPINLOCK(&lock) {
		bool running;

		look_for_samples();
		running = recording == state.recording && state.activity == MEASURE_RECORDING;
		/* Also false for a number that no recording has yet. */
		if (recording != 0 && state.recording - recording < HISTORY) {
			result = running ? MEASURE_RUNNING
					 : (enum measure_result)results[recording % HISTORY].result;
			if (missed != NULL) {
				*missed = running ? state.missed
						  : results[recording % HISTORY].missed;
			}
		}
	}

	return result;
}

int measure_value(size_t channel, int32_t *millivolt)
{
	int rc = 0;

	if (channel >= CHANNELS) {
		return -EINVAL;
	}

	K_SPINLOCK(&lock) {
		look_for_samples();
		if (state.fault != MEASURE_FAULT_NONE) {
			rc = -EIO;
		} else {
			*millivolt = values[channel];
		}
	}

	return rc;
}

void measure_get(struct measure_state *out)
{
	K_SPINLOCK(&lock) {
		look_for_samples();
		*out = state;
	}
}

static bool same_state(const struct measure_state *a, const struct measure_state *b)
{
	return a->activity == b->activity && a->fault == b->fault && a->fluid == b->fluid &&
	       a->fluid_us == b->fluid_us && a->recording == b->recording && a->ended == b->ended &&
	       a->result == b->result && a->missed == b->missed && a->lost == b->lost;
}

/*
 * zbus runs the listeners in the thread that publishes, and it can block. This
 * is why the sampling thread does not publish.
 */
static void publish(void *p1, void *p2, void *p3)
{
	static struct measure_block samples;
	struct measure_state published = {0};
	struct measure_state message;
	enum measure_fault logged = MEASURE_FAULT_NONE;
	uint32_t waiting = 0;
	bool starting = false;

	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	while (true) {
		/* Also without a sample, to see that the ADC does not answer. */
		(void)k_sem_take(&change, K_USEC(STALE_US));

		/*
		 * Only the blocks that are older than this state go out before it. With
		 * a slow listener, new ones come all the time.
		 */
		K_SPINLOCK(&lock) {
			look_for_samples();
			message = state;
			waiting = k_msgq_num_used_get(&blocks);
			starting = state.fault == MEASURE_FAULT_ADC && last_answer_us == 0 &&
				   now_us() <= STALE_US;
		}
		/* The ADC has some time for its first answer. */
		if (starting) {
			continue;
		}
		if (message.fault != logged) {
			/* The initialization logs the other fault. */
			if (message.fault == MEASURE_FAULT_ADC) {
				LOG_ERR("the ADC gives no samples");
			} else if (message.fault == MEASURE_FAULT_NONE) {
				LOG_INF("the ADC gives samples again");
			}
			logged = message.fault;
		}
		for (; waiting > 0; waiting--) {
			(void)k_msgq_get(&blocks, &samples, K_NO_WAIT);
			(void)zbus_chan_pub(&measure_block_chan, &samples, K_FOREVER);
		}
		if (!same_state(&message, &published) &&
		    zbus_chan_pub(&measure_chan, &message, K_FOREVER) == 0) {
			published = message;
		}
	}
}

/* The highest voltage of the detector, which depends on the gain and on the reference. */
static bool threshold_in_range(void)
{
	const struct adc_dt_spec *spec = &channels[FLUID_CHANNEL];
	int32_t highest = BIT_MASK(spec->resolution - (spec->channel_cfg.differential ? 1 : 0));

	if (adc_raw_to_millivolts_dt(spec, &highest) != 0 || highest < FLUID_ON) {
		LOG_ERR("the detector cannot reach its threshold");
		return false;
	}

	return true;
}

static bool init_channels(void)
{
	uint32_t used = 0;

	ARRAY_FOR_EACH(channels, i) {
		if (!adc_is_ready_dt(&channels[i]) || adc_channel_setup_dt(&channels[i]) != 0) {
			return false;
		}
		/* One result for each channel, all with the same settings. */
		if ((used & BIT(channels[i].channel_id)) != 0 ||
		    channels[i].resolution != channels[0].resolution) {
			LOG_ERR("the channel %s does not fit to the others", names[i]);
			return false;
		}
		used |= BIT(channels[i].channel_id);
	}

	return threshold_in_range();
}

static K_THREAD_STACK_DEFINE(sampling_stack, CONFIG_BRIDLE_ASSAY_MEASURE_THREAD_STACK_SIZE);
static K_THREAD_STACK_DEFINE(publisher_stack, CONFIG_BRIDLE_ASSAY_MEASURE_PUBLISHER_STACK_SIZE);
static struct k_thread sampling_thread;
static struct k_thread publisher_thread;

static int measure_init(void)
{
	bool ready = init_channels();

	if (!ready) {
		LOG_ERR("the ADC is not ready, measuring off");
		state.fault = MEASURE_FAULT_DEVICE;
		k_sem_give(&change);
	}
	/* The first state. With a good ADC, its fault ends with the first sample. */
	measure_observe_state(now_us(), &state);

	k_thread_create(&publisher_thread, publisher_stack, K_THREAD_STACK_SIZEOF(publisher_stack),
			publish, NULL, NULL, NULL, CONFIG_BRIDLE_ASSAY_MEASURE_PUBLISHER_PRIORITY,
			0, K_NO_WAIT);
	k_thread_name_set(&publisher_thread, "measure_pub");

	if (!ready) {
		return -ENODEV;
	}

	k_thread_create(&sampling_thread, sampling_stack, K_THREAD_STACK_SIZEOF(sampling_stack),
			sample_channels, NULL, NULL, NULL,
			CONFIG_BRIDLE_ASSAY_MEASURE_THREAD_PRIORITY, 0, K_NO_WAIT);
	k_thread_name_set(&sampling_thread, "measure");

	return 0;
}
SYS_INIT(measure_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
