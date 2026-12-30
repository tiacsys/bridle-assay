/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/* The emulated tube between the syringe and the fluid detector. */

#include <zephyr/kernel.h>
#include <zephyr/ztest.h>

#include <bridle_assay/measure.h>
#include <bridle_assay/pump.h>
#include <bridle_assay/signals.h>
#include <bridle_assay/syringe.h>
#include <bridle_assay/tube.h>

#include "app_test.h"

/* One motor step, and the rounding. */
#define STEP 4

static void move(int32_t volume_ul)
{
	zassert_ok(pump_move(volume_ul, pump_max_rate(), NULL));
	wait_for_pump();
}

/* Wait for the next samples, then ask the detector. */
static bool fluid(void)
{
	struct measure_state state;

	k_msleep(50);
	measure_get(&state);
	zassert_equal(state.fault, MEASURE_FAULT_NONE);

	return state.fluid;
}

static void before(void *fixture)
{
	ARG_UNUSED(fixture);

	reset_hardware();
	signals_reset();
	tube_insert(0);
}

ZTEST_SUITE(tube, NULL, NULL, before, NULL, NULL);

ZTEST(tube, test_liquid_beyond_the_volume_reaches_the_detector)
{
	/* No variation in the tests. */
	zassert_equal(tube_volume(), 3000, "%u", tube_volume());
	move(5000);
	zassert_equal(tube_content(), 0, "drawing fills the tube");

	move(-3000);
	zassert_within(tube_content(), 3000, STEP, "%u", tube_content());
	zassert_equal(signals_get_fluid(), 0);
	zassert_false(fluid());

	move(-50);
	zassert_within(signals_get_fluid(), 50, STEP, "%u", signals_get_fluid());

	move(-1950);
	zassert_within(tube_content(), 5000, STEP, "%u", tube_content());
	zassert_equal(signals_get_fluid(), 100);
	zassert_true(fluid());
}

ZTEST(tube, test_the_valve_draws_from_the_reservoir)
{
	move(4000);
	move(-4000);
	zassert_true(fluid());
	/* Nothing comes back out of the tube. */
	move(4000);
	zassert_within(tube_content(), 4000, STEP, "%u", tube_content());
	zassert_true(fluid());
}

ZTEST(tube, test_homing_pushes_only_what_the_syringe_holds)
{
	for (int i = 0; i < 3; i++) {
		zassert_ok(pump_home(NULL));
		wait_for_pump();
	}
	zassert_equal(tube_content(), 0, "%u", tube_content());

	move(500);
	zassert_ok(pump_home(NULL));
	wait_for_pump();
	zassert_within(tube_content(), 500, STEP, "%u", tube_content());
}

ZTEST(tube, test_a_new_tube_is_empty)
{
	move(4000);
	move(-4000);
	zassert_true(fluid());
	tube_insert(1000);
	zassert_equal(tube_content(), 0);
	zassert_equal(tube_volume(), 1000);
	zassert_false(fluid());

	move(2000);
	move(-900);
	zassert_false(fluid());
	move(-200);
	zassert_true(fluid());
}
