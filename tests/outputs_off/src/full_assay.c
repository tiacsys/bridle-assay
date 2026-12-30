/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The complete assay of the application: app/scripts/full_assay.lua. The script
 * is unchanged, except that it records for a shorter time.
 */

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/ztest.h>

#include <bridle/script/script.h>

#include <bridle_assay/heater.h>
#include <bridle_assay/heater_plant.h>
#include <bridle_assay/measure.h>
#include <bridle_assay/pump.h>
#include <bridle_assay/signals.h>
#include <bridle_assay/syringe.h>
#include <bridle_assay/tube.h>

#include "app_test.h"

/* The default of the parameter "record", and a short one for the tests */
#define DURATION       "record = { 60,"
#define SHORT_DURATION "record = { 02,"
#define SAMPLES        (2 * MSEC_PER_SEC / CONFIG_BRIDLE_ASSAY_MEASURE_PERIOD_MS)

/* 60 % of the detector is the threshold: 60 ul. The noise can switch it earlier. */
#define DETECTED 60
/* The pump pushes 5 ul in 10 ms: one sample, the threads and the noise. */
#define LATE     20
#define EARLY    10

static uint32_t samples;
/* Something happens to the heater while the script records. */
static void (*disturb)(void);

static void on_block(const struct zbus_channel *chan)
{
	const struct measure_block *block = zbus_chan_const_msg(chan);

	samples += block->samples;
	if (disturb != NULL) {
		disturb();
		disturb = NULL;
	}
}

ZBUS_LISTENER_DEFINE(full_assay_listener, on_block);
ZBUS_CHAN_ADD_OBS(measure_block_chan, full_assay_listener, 0);

static void run(enum script_result expected)
{
	static char text[4096];
	const struct script *assay = script_find("full_assay");
	char *duration;

	zassert_not_null(assay);
	zassert_true(assay->size < sizeof(text));
	memcpy(text, assay->text, assay->size);
	text[assay->size] = '\0';
	duration = strstr(text, DURATION);
	zassert_not_null(duration, "the script has no " DURATION);
	memcpy(duration, SHORT_DURATION, strlen(SHORT_DURATION));

	samples = 0;
	run_script(text, expected);
}

static void before(void *fixture)
{
	ARG_UNUSED(fixture);

	disturb = NULL;
	heater_plant_fail_sensor(false);
	reset_hardware();
	signals_reset();
	tube_insert(0);
	k_msleep(50);
}

ZTEST_SUITE(full_assay, NULL, NULL, before, NULL, NULL);

ZTEST(full_assay, test_the_detector_stops_the_pump)
{
	run(SCRIPT_DONE);
	zassert_between_inclusive(content_at_detection, 3000 + DETECTED - EARLY,
				  3000 + DETECTED + LATE, "%u", content_at_detection);
	zassert_equal(samples, SAMPLES, "%u", samples);
	zassert_equal(syringe_get_volume(), 0, "%d", syringe_get_volume());
	zassert_false(heater_plant_element_is_on());

	/* A second run needs a new tube. It is like the first one. */
	run(SCRIPT_FAILED);
	expect_message("fluid at the detector, insert a new tube");
	zassert_false(heater_plant_element_is_on());
	tube_insert(2000);
	run(SCRIPT_DONE);
	zassert_between_inclusive(content_at_detection, 2000 + DETECTED - EARLY,
				  2000 + DETECTED + LATE, "%u", content_at_detection);
}

ZTEST(full_assay, test_no_fluid_at_the_detector)
{
	/* The tube is larger than the volume that the script pushes. */
	tube_insert(6000);
	run(SCRIPT_FAILED);
	expect_message("no fluid at the detector, although the syringe is empty");
	zassert_within(tube_content(), 5000, 4, "the limit is wrong: %u", tube_content());
	zassert_equal(samples, 0);
	zassert_false(heater_plant_element_is_on());
}

/* The pump ends just at the detector. The sample that shows it comes a little later. */
ZTEST(full_assay, test_fluid_with_the_last_drop)
{
	tube_insert(5000 - DETECTED - 2);
	run(SCRIPT_DONE);
}

/* As after an aborted run. The rest would go into the new tube, and nobody sees it. */
ZTEST(full_assay, test_rest_in_the_syringe)
{
	zassert_ok(pump_move(1937, pump_max_rate(), NULL));
	wait_for_pump();
	run(SCRIPT_FAILED);
	expect_message("the syringe is not empty");
	zassert_equal(tube_content(), 0, "%u", tube_content());

	/* What the message tells. */
	zassert_ok(pump_home(NULL));
	wait_for_pump();
	tube_insert(0);
	run(SCRIPT_DONE);
	zassert_within(content_at_detection, 3000 + DETECTED, LATE, "%u", content_at_detection);
}

static void fail_sensor(void)
{
	heater_plant_fail_sensor(true);
}

static void switch_off(void)
{
	(void)heater_off();
}

ZTEST(full_assay, test_sensor_failure_in_the_recording)
{
	disturb = fail_sensor;
	run(SCRIPT_FAILED);
	expect_message("heater: sensor failure");
	zassert_true(samples < SAMPLES / 2, "%u samples", samples);
	zassert_false(heater_plant_element_is_on());
}

ZTEST(full_assay, test_heater_off_in_the_recording)
{
	disturb = switch_off;
	run(SCRIPT_FAILED);
	expect_message("the heater does not hold the temperature");
	zassert_true(samples < SAMPLES / 2, "%u samples", samples);
}

/* Somebody else records: the script fails before anything moves. */
ZTEST(full_assay, test_a_recording_of_somebody_else)
{
	uint32_t recording;

	zassert_ok(measure_start(10 * MSEC_PER_SEC, &recording));
	run(SCRIPT_FAILED);
	expect_message("a recording runs already");
	zassert_equal(tube_content(), 0, "%u", tube_content());
	zassert_equal(syringe_get_volume(), 0, "%d", syringe_get_volume());
	zassert_false(heater_plant_element_is_on());
}
