/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/drivers/adc.h>
#include <zephyr/drivers/adc/adc_emul.h>
#include <zephyr/kernel.h>
#include <zephyr/ztest.h>

#include <bridle_assay/measure.h>
#include <bridle_assay/signals.h>

#define MEASURE   DT_INST(0, tiac_assay_measure)
#define ADC       DEVICE_DT_GET(DT_IO_CHANNELS_CTLR(MEASURE))
#define CHANNELS  DT_PROP_LEN(MEASURE, io_channels)
#define FLUID_ON  DT_PROP(MEASURE, fluid_on_millivolt)
#define FLUID_OFF DT_PROP(MEASURE, fluid_off_millivolt)
#define PERIOD_MS CONFIG_BRIDLE_ASSAY_MEASURE_PERIOD_MS

/* A voltage goes to a raw value and back: each way can cut one off. */
#define ROUNDING 2

/* The channel that tells the time, see clock_voltage(). */
#define CLOCK     1
#define CLOCK_END 3000

#define MAX_SAMPLES 700

static const uint8_t adc_ids[] = {
	DT_IO_CHANNELS_INPUT_BY_IDX(MEASURE, 0),
	DT_IO_CHANNELS_INPUT_BY_IDX(MEASURE, 1),
	DT_IO_CHANNELS_INPUT_BY_IDX(MEASURE, 2),
	DT_IO_CHANNELS_INPUT_BY_IDX(MEASURE, 3),
};
BUILD_ASSERT(ARRAY_SIZE(adc_ids) == CHANNELS);

/* What the listeners got, one entry for each sample. */
static struct {
	uint64_t time_us;
	uint32_t place;
	int16_t values[CHANNELS];
} got[MAX_SAMPLES];
static size_t got_count;
static size_t blocks;
static uint32_t blocks_of;

static struct measure_state last_message;
static int fluid_changes;
static size_t got_before_end; /* Samples that came before the end of the recording. */

static bool block_listener;
static int32_t listener_ms; /* How long the listener needs for a block. */
static K_SEM_DEFINE(unblock, 0, 1);

static void on_block(const struct zbus_channel *chan)
{
	const struct measure_block *block = zbus_chan_const_msg(chan);

	if (block_listener) {
		(void)k_sem_take(&unblock, K_FOREVER);
	}

	k_msleep(listener_ms);

	blocks++;
	blocks_of = block->recording;
	for (size_t i = 0; i < block->samples && got_count < MAX_SAMPLES; i++) {
		got[got_count].time_us = block->time_us + (uint64_t)i * block->period_us;
		got[got_count].place = block->first + i;
		memcpy(got[got_count].values, &block->values[i * block->channels],
		       sizeof(got[0].values));
		got_count++;
	}
}

static void on_state(const struct zbus_channel *chan)
{
	const struct measure_state *message = zbus_chan_const_msg(chan);

	if (message->fluid != last_message.fluid) {
		fluid_changes++;
	}
	if (message->ended != last_message.ended) {
		got_before_end = got_count;
	}
	last_message = *message;
}

ZBUS_LISTENER_DEFINE(block_listener_def, on_block);
ZBUS_CHAN_ADD_OBS(measure_block_chan, block_listener_def, 0);
ZBUS_LISTENER_DEFINE(state_listener_def, on_state);
ZBUS_CHAN_ADD_OBS(measure_chan, state_listener_def, 0);

/* The ADC needs a long time for the next reads. */
static int slow_reads;
static int32_t slow_ms;

static int slow_voltage(const struct device *dev, unsigned int id, void *data, uint32_t *millivolt)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(id);
	ARG_UNUSED(data);

	if (slow_reads > 0) {
		slow_reads--;
		k_msleep(slow_ms);
	}
	*millivolt = 1000;

	return 0;
}

static int make_reads_slow(int reads, int32_t ms)
{
	slow_reads = reads;
	slow_ms = ms;

	return adc_emul_value_func_set(ADC, adc_ids[CLOCK], slow_voltage, NULL);
}

static enum measure_fault fault_after_start = MEASURE_FAULT_DEVICE;

static void look_after_start(struct k_timer *timer)
{
	struct measure_state state;

	ARG_UNUSED(timer);

	measure_get(&state);
	fault_after_start = state.fault;
}

static K_TIMER_DEFINE(start_timer, look_after_start, NULL);

/* The first read after the start is a slow one. */
static int slow_start(void)
{
	k_timer_start(&start_timer, K_MSEC(3 * PERIOD_MS), K_NO_WAIT);

	return make_reads_slow(1, 2);
}
SYS_INIT(slow_start, APPLICATION, 0);

/* The voltage is the time in milliseconds: the test sees when the ADC sampled. */
static int clock_voltage(const struct device *dev, unsigned int id, void *data, uint32_t *millivolt)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(id);
	ARG_UNUSED(data);

	*millivolt = k_uptime_get() % CLOCK_END;

	return 0;
}

static void use_clock(void)
{
	zassert_ok(adc_emul_value_func_set(ADC, adc_ids[CLOCK], clock_voltage, NULL));
}

/* The time stamp of each sample is true to 1 ms. */
static void check_clock(void)
{
	for (size_t i = 0; i < got_count; i++) {
		int32_t expected = (int32_t)(got[i].time_us / USEC_PER_MSEC % CLOCK_END);
		int32_t error = abs(got[i].values[CLOCK] - expected);

		error = MIN(error, CLOCK_END - error);
		zassert_true(error <= 1 + ROUNDING, "sample %u: %d instead of %d", got[i].place,
			     got[i].values[CLOCK], expected);
	}
}

static struct measure_state get(void)
{
	struct measure_state s;

	measure_get(&s);

	return s;
}

static uint32_t start(uint32_t duration_ms)
{
	uint32_t number = 0;

	/* Late blocks of the last recording must not count. */
	k_msleep(5);
	got_count = 0;
	blocks = 0;
	zassert_ok(measure_start(duration_ms, &number));

	return number;
}

/* Wait for the end and for the messages. */
static void finish(uint32_t number, uint32_t timeout_ms)
{
	int64_t end = k_uptime_get() + timeout_ms;

	while (measure_recording_result(number, NULL) == MEASURE_RUNNING) {
		zassert_true(k_uptime_get() < end, "the recording does not end");
		k_msleep(PERIOD_MS);
	}
	k_msleep(PERIOD_MS);
}

static void before(void *fixture)
{
	ARG_UNUSED(fixture);

	block_listener = false;
	listener_ms = 0;
	k_sem_give(&unblock);
	measure_stop();
	signals_reset();
	/* After a fault, the next try comes after one second. */
	for (int i = 0; i < 200 && get().fault != MEASURE_FAULT_NONE; i++) {
		k_msleep(10);
	}
	k_msleep(3 * PERIOD_MS);
	k_sem_reset(&unblock);
	fluid_changes = 0;
}

ZTEST_SUITE(measure, NULL, NULL, before, NULL, NULL);

ZTEST(measure, test_a_recording_is_complete)
{
	uint32_t missed = UINT32_MAX;
	uint32_t number = start(5000);

	zassert_equal(measure_recording_result(number, NULL), MEASURE_RUNNING);
	finish(number, 6000);

	zassert_equal(measure_recording_result(number, &missed), MEASURE_FINISHED);
	zassert_equal(missed, 0);
	zassert_equal(get().samples, 5000 / PERIOD_MS);
	zassert_equal(get().lost, 0);
	zassert_equal(got_count, 5000 / PERIOD_MS, "%zu", got_count);
	zassert_equal(blocks, DIV_ROUND_UP(got_count, CONFIG_BRIDLE_ASSAY_MEASURE_BLOCK_SAMPLES));
	zassert_equal(blocks_of, number);
	/* The samples come first, then the message about the end. */
	zassert_equal(last_message.ended, number);
	zassert_equal(got_before_end, got_count);

	for (size_t i = 0; i < got_count; i++) {
		int64_t error = got[i].time_us - got[0].time_us - i * PERIOD_MS * USEC_PER_MSEC;

		zassert_equal(got[i].place, i);
		zassert_true(llabs(error) <= USEC_PER_MSEC, "sample %zu: %lld us", i, error);
	}
}

ZTEST(measure, test_the_time_is_that_of_the_sample)
{
	use_clock();
	finish(start(4000), 5000);
	zassert_equal(got_count, 4000 / PERIOD_MS);
	check_clock();
}

ZTEST(measure, test_late_and_missing_samples_show)
{
	uint32_t missed = 0;
	uint32_t number;
	size_t gaps = 0;

	use_clock();
	number = start(1000);
	/* Until a sampling time, so that the sample after the gap is 5 ms late. */
	k_sleep(K_TIMEOUT_ABS_MS(ROUND_UP(k_uptime_get() + 200, PERIOD_MS)));
	/* This thread is cooperative: nobody else runs in this time. */
	k_busy_wait((3 * PERIOD_MS + PERIOD_MS / 2) * USEC_PER_MSEC);
	finish(number, 2000);

	zassert_equal(measure_recording_result(number, &missed), MEASURE_FINISHED);
	zassert_between_inclusive(missed, 2, 4, "%u", missed);
	zassert_equal(get().samples + missed, 1000 / PERIOD_MS);
	zassert_equal(got_count, get().samples);
	for (size_t i = 1; i < got_count; i++) {
		gaps += got[i].place != got[i - 1].place + 1 ? 1 : 0;
	}
	zassert_equal(gaps, 1);
	/* Also the late sample after the gap has its true time. */
	check_clock();
}

ZTEST(measure, test_samples_missing_at_the_start_count)
{
	uint32_t missed = 0;
	uint32_t number;

	k_sleep(K_TIMEOUT_ABS_MS(ROUND_UP(k_uptime_get() + PERIOD_MS, PERIOD_MS)));
	number = start(1000);
	/* The first sampling times pass without the sampling thread. */
	k_busy_wait(3 * PERIOD_MS * USEC_PER_MSEC);
	finish(number, 2000);

	zassert_equal(measure_recording_result(number, &missed), MEASURE_FINISHED);
	zassert_between_inclusive(missed, 2, 3, "%u", missed);
	zassert_equal(got_count + missed, 1000 / PERIOD_MS);
	zassert_equal(got[0].place, missed);
}

ZTEST(measure, test_channels_do_not_mix)
{
	for (size_t i = 0; i < CHANNELS; i++) {
		zassert_ok(adc_emul_const_value_set(ADC, adc_ids[i], 500 * (i + 1)));
	}
	finish(start(100), 1000);

	zassert_equal(measure_channels(), CHANNELS);
	for (size_t i = 0; i < CHANNELS; i++) {
		int32_t value = 0;

		zassert_ok(measure_value(i, &value));
		zassert_within(value, 500 * (i + 1), ROUNDING, "channel %zu: %d", i, value);
		zassert_equal(got[0].values[i], value);
		zassert_not_null(measure_channel_name(i));
	}
	zassert_str_equal(measure_channel_name(0), "fluid");
	zassert_is_null(measure_channel_name(CHANNELS));
	zassert_equal(measure_value(CHANNELS, &(int32_t){0}), -EINVAL);
}

/* Move the fluid slowly, and count how often the signal crosses @a threshold. */
static size_t move_fluid(int from, int to, int32_t threshold)
{
	uint32_t number = start(5000);
	size_t crossings = 0;

	for (int i = 0; i <= 100; i++) {
		signals_set_fluid(from + (to - from) * i / 100);
		k_msleep(40);
	}
	finish(number, 5000);
	for (size_t i = 1; i < got_count; i++) {
		crossings += (got[i].values[0] >= threshold) != (got[i - 1].values[0] >= threshold);
	}

	return crossings;
}

ZTEST(measure, test_detector_changes_once_with_noise)
{
	uint64_t change_us;

	zassert_false(get().fluid);
	/* Almost as much noise as the two thresholds allow. */
	signals_set_noise((FLUID_ON - FLUID_OFF) / 2 - 10, 1);

	/* One threshold alone would change several times. */
	zassert_true(move_fluid(0, 100, FLUID_ON) > 1);
	zassert_true(get().fluid);
	zassert_equal(fluid_changes, 1, "%d changes", fluid_changes);

	/* The time is that of the first sample above the threshold. */
	change_us = get().fluid_us;
	for (size_t i = 0; i < got_count; i++) {
		if (got[i].values[0] >= FLUID_ON) {
			zassert_within(got[i].time_us, change_us, USEC_PER_MSEC);
			break;
		}
	}

	zassert_true(move_fluid(100, 0, FLUID_OFF) > 1);
	zassert_false(get().fluid);
	zassert_equal(fluid_changes, 2, "%d changes", fluid_changes);
}

ZTEST(measure, test_detector_works_without_a_recording)
{
	signals_set_fluid(100);
	k_msleep(3 * PERIOD_MS);
	zassert_equal(get().activity, MEASURE_IDLE);
	zassert_true(get().fluid);
	zassert_true(last_message.fluid);
}

/* Record the fluid channel. Its voltage is constant, except for the noise. */
static void record_noise(uint32_t seed, int16_t *values, size_t count)
{
	uint32_t number;

	/* No sample between the two calls: this thread is cooperative. */
	signals_set_noise(100, seed);
	zassert_ok(measure_start(count * PERIOD_MS, &number));
	got_count = 0;
	finish(number, 5000);
	zassert_equal(got_count, count);
	for (size_t i = 0; i < count; i++) {
		values[i] = got[i].values[0];
	}
}

ZTEST(measure, test_noise_is_reproducible)
{
	static int16_t first[50];
	static int16_t second[50];
	size_t equal = 0;

	record_noise(7, first, ARRAY_SIZE(first));
	record_noise(7, second, ARRAY_SIZE(second));
	ARRAY_FOR_EACH(first, i) {
		zassert_equal(first[i], second[i], "sample %zu", i);
	}

	record_noise(8, second, ARRAY_SIZE(second));
	ARRAY_FOR_EACH(first, i) {
		equal += first[i] == second[i] ? 1 : 0;
	}
	zassert_true(equal < ARRAY_SIZE(first) / 4, "%zu equal samples", equal);
}

ZTEST(measure, test_stop_delivers_all_samples)
{
	uint32_t number = start(5000);

	k_msleep(255);
	measure_stop();
	zassert_equal(measure_recording_result(number, NULL), MEASURE_STOPPED);
	k_msleep(PERIOD_MS);
	zassert_between_inclusive(got_count, 24, 27, "%zu", got_count);
	zassert_equal(got_count, get().samples);
	zassert_equal(last_message.result, MEASURE_STOPPED);
	/* Without a recording, this does nothing. */
	measure_stop();
	zassert_equal(get().ended, number);
}

ZTEST(measure, test_refused_recordings)
{
	uint32_t number = 0;

	zassert_equal(measure_start(0, NULL), -EINVAL);
	zassert_equal(measure_start(PERIOD_MS - 1, NULL), -EINVAL);
	zassert_equal(measure_start(MEASURE_MAX_DURATION_MS + 1, NULL), -EINVAL);
	zassert_equal(measure_recording_result(0, NULL), MEASURE_UNKNOWN);

	zassert_ok(measure_start(MEASURE_MAX_DURATION_MS, &number));
	zassert_equal(measure_start(1000, NULL), -EBUSY);
	zassert_equal(measure_recording_result(number + 1, NULL), MEASURE_UNKNOWN);
	measure_stop();
}

ZTEST(measure, test_old_results_stay_for_a_while)
{
	uint32_t number = start(PERIOD_MS);

	finish(number, 1000);
	for (int i = 0; i < 7; i++) {
		zassert_ok(measure_start(1000, NULL));
		measure_stop();
	}
	zassert_equal(measure_recording_result(number, NULL), MEASURE_FINISHED);
	zassert_ok(measure_start(1000, NULL));
	zassert_equal(measure_recording_result(number, NULL), MEASURE_UNKNOWN);
}

ZTEST(measure, test_a_short_adc_error_is_only_a_gap)
{
	uint32_t missed = 0;
	uint32_t number = start(1000);

	k_msleep(100);
	signals_fail_adc(true);
	k_msleep(3 * PERIOD_MS);
	zassert_equal(get().fault, MEASURE_FAULT_NONE);
	signals_fail_adc(false);
	finish(number, 2000);

	zassert_equal(measure_recording_result(number, &missed), MEASURE_FINISHED);
	zassert_between_inclusive(missed, 2, 4, "%u", missed);
	zassert_equal(got_count + missed, 1000 / PERIOD_MS);
}

ZTEST(measure, test_a_long_adc_error_ends_the_recording)
{
	uint32_t number = start(5000);
	int32_t value;

	k_msleep(100);
	signals_fail_adc(true);
	k_msleep(15 * PERIOD_MS);

	zassert_equal(measure_recording_result(number, NULL), MEASURE_FAILED);
	zassert_equal(last_message.fault, MEASURE_FAULT_ADC);
	zassert_equal(got_count, get().samples);
	zassert_equal(measure_value(0, &value), -EIO);
	zassert_equal(measure_start(1000, NULL), -EIO);

	signals_fail_adc(false);
	k_msleep(1100);
	zassert_equal(last_message.fault, MEASURE_FAULT_NONE);
	zassert_ok(measure_value(0, &value));
}

static int stuck_voltage(const struct device *dev, unsigned int id, void *data, uint32_t *millivolt)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(id);
	ARG_UNUSED(data);

	(void)k_sem_take(&unblock, K_FOREVER);
	*millivolt = 0;

	return 0;
}

ZTEST(measure, test_adc_that_does_not_answer_is_a_fault)
{
	uint32_t number = start(5000);

	k_msleep(100);
	zassert_ok(adc_emul_value_func_set(ADC, adc_ids[CLOCK], stuck_voltage, NULL));
	k_msleep(15 * PERIOD_MS);
	/* A message tells it, nobody has to ask. */
	zassert_equal(last_message.fault, MEASURE_FAULT_ADC);
	zassert_equal(measure_recording_result(number, NULL), MEASURE_FAILED);
}

/* The first command after the start must work, also with a slow first read. */
ZTEST(measure, test_a_slow_first_read_is_not_a_fault)
{
	zassert_equal(k_timer_status_get(&start_timer), 1);
	zassert_equal(fault_after_start, MEASURE_FAULT_NONE);
}

ZTEST(measure, test_a_slow_read_is_only_a_missing_sample)
{
	uint32_t missed = 0;
	uint32_t number = start(1000);

	k_msleep(100);
	zassert_ok(make_reads_slow(1, 2));
	finish(number, 2000);

	zassert_equal(measure_recording_result(number, &missed), MEASURE_FINISHED);
	zassert_equal(missed, 1, "%u", missed);
	zassert_equal(got_count, 1000 / PERIOD_MS - 1);
}

/* The time of the samples is not known, but the ADC works. */
ZTEST(measure, test_values_and_detector_work_with_a_slow_adc)
{
	uint32_t missed = 0;
	uint32_t number;
	int32_t value;

	zassert_ok(make_reads_slow(INT_MAX, 2));
	k_msleep(200);
	number = start(500);
	signals_set_fluid(100);
	finish(number, 1000);

	zassert_equal(last_message.fault, MEASURE_FAULT_NONE);
	zassert_true(last_message.fluid);
	zassert_ok(measure_value(CLOCK, &value));
	zassert_within(value, 1000, ROUNDING);
	zassert_equal(measure_recording_result(number, &missed), MEASURE_FINISHED);
	zassert_equal(missed, 500 / PERIOD_MS, "%u", missed);
	zassert_equal(got_count, 0);
}

/* 120 ms without an answer are a fault, but the next read is good. */
ZTEST(measure, test_a_very_slow_read_does_not_cost_a_second)
{
	zassert_ok(make_reads_slow(1, 12 * PERIOD_MS));
	k_msleep(12 * PERIOD_MS);
	zassert_equal(last_message.fault, MEASURE_FAULT_ADC);
	k_msleep(4 * PERIOD_MS);
	zassert_equal(last_message.fault, MEASURE_FAULT_NONE);
}

ZTEST(measure, test_a_slow_listener_does_not_stop_the_sampling)
{
	uint32_t missed = UINT32_MAX;
	uint32_t number = start(3000);
	uint32_t lost;

	k_msleep(200);
	block_listener = true;
	k_msleep(3000);
	zassert_equal(measure_recording_result(number, &missed), MEASURE_FINISHED);
	zassert_equal(missed, 0);
	lost = get().lost;
	zassert_true(lost > 0);

	block_listener = false;
	k_sem_give(&unblock);
	k_msleep(50);
	zassert_equal(got_count + lost, 3000 / PERIOD_MS, "%zu and %u", got_count, lost);
	zassert_equal(last_message.lost, lost);
}

ZTEST(measure, test_a_slow_listener_does_not_hold_back_the_detector)
{
	uint32_t number = start(5000);

	/* Longer than the time of a block, so new blocks always wait. */
	listener_ms = 3 * CONFIG_BRIDLE_ASSAY_MEASURE_BLOCK_SAMPLES * PERIOD_MS / 2;
	k_msleep(1000);
	signals_set_fluid(100);
	/* At most a full queue, twice: this round and the next one. */
	k_msleep(2 * (CONFIG_BRIDLE_ASSAY_MEASURE_BLOCK_QUEUE + 1) * listener_ms);
	zassert_equal(measure_recording_result(number, NULL), MEASURE_RUNNING);
	zassert_true(last_message.fluid);

	/* Still the last block comes before the end. */
	k_msleep(5000);
	zassert_equal(last_message.ended, number);
	zassert_equal(got_before_end, got_count);
	zassert_equal(got_count + get().lost, 5000 / PERIOD_MS);
}
