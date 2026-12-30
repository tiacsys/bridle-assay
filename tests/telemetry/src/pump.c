/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

#include <zephyr/kernel.h>
#include <zephyr/ztest.h>

#include <bridle/telemetry/telemetry.h>

#include <bridle_assay/pump.h>
#include <bridle_assay/syringe.h>

#include "reader.h"

#define PERIOD CONFIG_BRIDLE_ASSAY_PUMP_TELEMETRY_PERIOD_MS

static void wait_idle(void)
{
	struct pump_state state;

	do {
		k_msleep(10);
		pump_get(&state);
	} while (state.activity != PUMP_IDLE);
}

static void before(void *fixture)
{
	struct pump_state state;

	ARG_UNUSED(fixture);

	pump_stop();
	syringe_reset_switches();
	syringe_set_volume(1000);
	/* A homing with a known position does not search far. Search two times. */
	for (int i = 0; i < 2; i++) {
		zassert_ok(pump_home(NULL));
		wait_idle();
	}
	pump_get(&state);
	zassert_equal(state.fault, PUMP_FAULT_NONE);
	reader_open();
}

static void after(void *fixture)
{
	ARG_UNUSED(fixture);

	reader_close();
}

ZTEST_SUITE(pump_telemetry, NULL, NULL, before, after, NULL);

ZTEST(pump_telemetry, test_volume_while_the_pump_moves)
{
	const struct change *change;
	const struct sample *last;
	uint64_t start = telemetry_now();

	/* 1 ml with 1 ml/s */
	zassert_ok(pump_move(1000, 1000, NULL));
	reader_run(2000);

	change = find_change("pump", "state", "moving", start);
	zassert_not_null(change);
	zassert_true(change->at - start <= MS);
	change = find_change("pump", "state", "idle", start);
	zassert_not_null(change);
	zassert_within(change->at - start, 1000 * MS, 20 * MS);

	/* The first and the last volume, and one in each period between them */
	zassert_within(volumes.count, 1000 / PERIOD + 2, 2, "%zu samples", volumes.count);
	zassert_equal(volumes.list[0].value, 0);
	for (size_t i = 0; i < volumes.count; i++) {
		/* 1 microlitre takes 1 ms. */
		zassert_within(volumes.list[i].value,
			       (int32_t)MIN((volumes.list[i].at - start) / MS, 1000), 5,
			       "%d ul after %d us", volumes.list[i].value,
			       (int)(volumes.list[i].at - start));
	}
	last = &volumes.list[volumes.count - 1];
	zassert_equal(last->value, 1000);
	zassert_within(last->at, change->at, MS);
}

ZTEST(pump_telemetry, test_homing)
{
	uint64_t start;

	zassert_ok(pump_move(500, pump_max_rate(), NULL));
	reader_run(1000);
	volumes.count = 0;
	start = telemetry_now();
	zassert_ok(pump_home(NULL));
	reader_run(3000);

	zassert_not_null(find_change("pump", "homed", "false", start));
	zassert_not_null(find_change("pump", "state", "homing", start));
	zassert_not_null(find_change("pump", "homed", "true", start));
	zassert_not_null(find_change("pump", "state", "idle", start));
	/* The volume is not known until the end. */
	zassert_equal(volumes.count, 1);
	zassert_equal(volumes.list[0].value, 0);
	zassert_equal(volumes.list[0].at, find_change("pump", "state", "idle", start)->at);
}

ZTEST(pump_telemetry, test_stop)
{
	struct pump_state state;
	uint64_t start;

	zassert_ok(pump_move(5000, pump_max_rate(), NULL));
	reader_run(777);
	start = telemetry_now();
	zassert_ok(pump_stop());
	reader_run(1000);

	zassert_not_null(find_change("pump", "state", "idle", start));
	zassert_true(find_change("pump", "state", "idle", start)->at - start <= MS);
	pump_get(&state);
	zassert_equal(volumes.list[volumes.count - 1].value, state.volume_ul);
	zassert_true(volumes.list[volumes.count - 1].at - start <= 2 * MS);
}

/* The control thread cannot run between the two moves. Both are visible. */
ZTEST(pump_telemetry, test_move_directly_after_a_move)
{
	uint64_t start = telemetry_now();
	const struct change *idle;
	const struct change *moving;

	zassert_ok(pump_move(100, 1000, NULL));
	k_sched_lock();
	k_busy_wait(150 * MS);
	zassert_ok(pump_move(100, 1000, NULL));
	k_sched_unlock();
	reader_run(500);

	idle = find_change("pump", "state", "idle", start);
	zassert_not_null(idle);
	moving = find_change("pump", "state", "moving", idle->at);
	zassert_not_null(moving);
	zassert_not_null(find_change("pump", "state", "idle", moving->at));
	zassert_equal(volumes.list[volumes.count - 1].value, 200);
}

ZTEST(pump_telemetry, test_fault)
{
	uint64_t start = telemetry_now();
	const struct sample *last;
	struct pump_state state;

	/* The full switch closes too early. */
	syringe_set_switches(-100, 500);
	zassert_ok(pump_move(1000, 1000, NULL));
	reader_run(2000);

	zassert_not_null(find_change("pump", "fault", "end switch", start));
	zassert_within(find_change("pump", "fault", "end switch", start)->at - start, 500 * MS,
		       20 * MS);
	zassert_not_null(find_change("pump", "homed", "false", start));
	zassert_not_null(find_change("pump", "state", "idle", start));

	/* The curve ends at the volume where the pump stopped. */
	pump_get(&state);
	last = &volumes.list[volumes.count - 1];
	zassert_equal(last->value, state.volume_ul, "%d ul, not %d", last->value, state.volume_ul);
	zassert_equal(last->at, find_change("pump", "state", "idle", start)->at);
}

/* The reader does not read, and the pump moves exactly. */
ZTEST(pump_telemetry, test_reader_that_hangs)
{
	for (int i = 0; i < 5; i++) {
		zassert_ok(pump_move(10000, pump_max_rate(), NULL));
		wait_idle();
		zassert_equal(syringe_get_volume(), 10000, "%d", syringe_get_volume());
		zassert_ok(pump_move(-10000, pump_max_rate(), NULL));
		wait_idle();
		zassert_equal(syringe_get_volume(), 0, "%d", syringe_get_volume());
	}
	reader_run(500);
	zassert_true(lost > 0);
}
