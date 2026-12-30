/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

#include <zephyr/kernel.h>
#include <zephyr/ztest.h>

#include <bridle/telemetry/telemetry.h>

#include <bridle_assay/measure.h>
#include <bridle_assay/signals.h>

#include "reader.h"

#define NODE     DT_INST(0, tiac_assay_measure)
#define PERIOD   CONFIG_BRIDLE_ASSAY_MEASURE_PERIOD_MS
#define FLUID_ON DT_PROP(NODE, fluid_on_millivolt)

#define SAMPLE_SIZE       (DT_PROP_LEN(NODE, io_channels) * sizeof(int16_t))
#define SAMPLES_PER_BLOCK (CONFIG_TELEMETRY_BLOCK_SIZE / SAMPLE_SIZE)

static size_t samples_between(uint64_t first, uint64_t last)
{
	size_t count = 0;

	for (size_t i = 0; i < signals.count; i++) {
		if (signals.list[i].at >= first && signals.list[i].at <= last) {
			count++;
		}
	}

	return count;
}

static void before(void *fixture)
{
	struct measure_state state;

	ARG_UNUSED(fixture);

	measure_stop();
	signals_reset();
	/* After a fault, the next try comes after one second. */
	do {
		k_msleep(5 * PERIOD);
		measure_get(&state);
	} while (state.fault != MEASURE_FAULT_NONE);
	reader_open();
}

static void after(void *fixture)
{
	ARG_UNUSED(fixture);

	reader_close();
}

ZTEST_SUITE(measure_telemetry, NULL, NULL, before, after, NULL);

ZTEST(measure_telemetry, test_new_reader_gets_all_states)
{
	zassert_not_null(find_change("measure", "recording", "false", 0));
	zassert_not_null(find_change("measure", "fluid", "false", 0));
	zassert_not_null(find_change("measure", "fault", "none", 0));
}

ZTEST(measure_telemetry, test_channels)
{
	int32_t value;

	zassert_equal(signals.channels, measure_channels());
	for (size_t i = 0; i < signals.channels; i++) {
		zassert_str_equal(signals.names[i], measure_channel_name(i));
		zassert_str_equal(signals.units[i], "mV");
	}

	/* Without noise, the detector has a constant voltage. */
	signals_set_noise(0, 1);
	k_msleep(5 * PERIOD);
	reader_run(500);
	zassert_ok(measure_value(0, &value));
	zassert_true(signals.count > 0);
	zassert_equal(signals.list[signals.count - 1].values[0], value);
}

/*
 * A new block starts if the time of a sample does not fit to the period of the
 * group. Thus full blocks show that the period is the real one.
 */
ZTEST(measure_telemetry, test_signals_without_a_recording)
{
	reader_run(5000);

	zassert_equal(signals.period_us, PERIOD * MS);
	/* Up to one block is still open. */
	zassert_between_inclusive(signals.count, 5000 / PERIOD - SAMPLES_PER_BLOCK - 1,
				  5000 / PERIOD + 1, "%zu", signals.count);
	zassert_equal(signals.blocks, DIV_ROUND_UP(signals.count, SAMPLES_PER_BLOCK),
		      "%zu samples in %zu blocks", signals.count, signals.blocks);
	for (size_t i = 1; i < signals.count; i++) {
		zassert_within(signals.list[i].at - signals.list[0].at, i * PERIOD * MS, MS);
	}
	zassert_equal(lost, 0);
}

ZTEST(measure_telemetry, test_a_recording_is_a_window)
{
	const struct change *begin;
	const struct change *end;
	uint64_t start;

	reader_run(300);
	start = telemetry_now();
	zassert_ok(measure_start(500, NULL));
	reader_run(1000);

	begin = find_change("measure", "recording", "true", start);
	zassert_not_null(begin);
	zassert_true(begin->at - start <= MS);
	end = find_change("measure", "recording", "false", start);
	zassert_not_null(end);
	zassert_equal(samples_between(begin->at, end->at), 500 / PERIOD);
	/* The curve goes on before and after the recording. */
	zassert_true(signals.list[0].at < begin->at);
	zassert_true(signals.list[signals.count - 1].at > end->at);
}

ZTEST(measure_telemetry, test_fluid_has_the_time_of_its_sample)
{
	const struct change *change;
	uint64_t start;

	reader_run(200);
	start = telemetry_now();
	signals_set_fluid(100);
	reader_run(500);

	change = find_change("measure", "fluid", "true", start);
	zassert_not_null(change);
	for (size_t i = 0; i < signals.count; i++) {
		if (signals.list[i].values[0] >= FLUID_ON) {
			zassert_within(signals.list[i].at, change->at, MS);
			return;
		}
	}
	ztest_test_fail();
}

ZTEST(measure_telemetry, test_failure_of_the_adc)
{
	const struct change *change;
	uint64_t start;
	uint64_t end;

	zassert_ok(measure_start(5000, NULL));
	reader_run(200);
	start = telemetry_now();
	signals_fail_adc(true);
	reader_run(500);
	/* The curve goes on until the failure, and the reader has it before the repair. */
	zassert_not_equal(samples_between(start - PERIOD * MS, start), 0);
	end = telemetry_now();
	signals_fail_adc(false);
	reader_run(1500);

	change = find_change("measure", "fault", "ADC failure", start);
	zassert_not_null(change);
	zassert_within(change->at, start, 12 * PERIOD * MS);
	zassert_not_null(find_change("measure", "recording", "false", start));
	/* The curve has a gap. The fault ends with the first sample after it. */
	zassert_equal(samples_between(start + PERIOD * MS, end), 0);
	change = find_change("measure", "fault", "none", end);
	zassert_not_null(change);
	zassert_not_equal(samples_between(change->at, change->at + MS), 0);
	zassert_equal(samples_between(end, change->at - MS), 0);
}
