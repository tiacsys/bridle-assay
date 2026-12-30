/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The parameters of the scripts of the application. A script can only declare
 * numbers, so its limits repeat values of the devicetree and of the emulated
 * parts. The limits are here once more, and each one is checked.
 */

#include <zephyr/devicetree.h>
#include <zephyr/kernel.h>
#include <zephyr/ztest.h>

#include <bridle/script/script.h>

#include <bridle_assay/heater.h>
#include <bridle_assay/heater_plant.h>
#include <bridle_assay/pump.h>
#include <bridle_assay/signals.h>
#include <bridle_assay/tube.h>

#include "app_test.h"

/* The application takes the variation from Kconfig, this test switches it off. */
#define TUBE_UL         DT_PROP(DT_COMPAT_GET_ANY_STATUS_OKAY(tiac_assay_tube), volume_microliter)
#define VARIATION       5
#define LARGEST_TUBE_UL (TUBE_UL + TUBE_UL * VARIATION / 100)

/* The limits. Above this temperature, the block does not stay at its target. */
#define WARM_MIN      30
#define WARM_MAX      90
#define COLD_MIN      22
#define COLD_MAX      60
#define ASSAY_VOL_MIN 0.1
#define FULL_VOL_MIN  3.5
#define VOL_MAX       10
#define RATE_MIN      0.2
#define RATE_MAX      2
#define TIME_MIN      1
#define TIME_MAX      3600
/* Long enough to see a block that does not stay at its target. */
#define LONG_RECORD   600

struct limit {
	const char *script;
	const char *name;
	double min;
	double max;
	/* The step just beyond a limit */
	double beyond;
};

static const struct limit limits[] = {
	{"assay", "warm", WARM_MIN, WARM_MAX, 0.1},
	{"assay", "cold", COLD_MIN, COLD_MAX, 0.1},
	{"assay", "volume", ASSAY_VOL_MIN, VOL_MAX, 0.01},
	{"assay", "incubate", TIME_MIN, TIME_MAX, 0.5},
	{"full_assay", "warm", WARM_MIN, WARM_MAX, 0.1},
	{"full_assay", "cold", COLD_MIN, COLD_MAX, 0.1},
	{"full_assay", "volume", FULL_VOL_MIN, VOL_MAX, 0.01},
	{"full_assay", "rate", RATE_MIN, RATE_MAX, 0.01},
	{"full_assay", "record", TIME_MIN, TIME_MAX, 0.5},
};

/* Given when the engine accepted the values, or when the run ended. */
static K_SEM_DEFINE(checked, 0, 1);
static K_SEM_DEFINE(done, 0, 1);
static enum script_result result;

static void on_params(const struct script *script, const struct script_param *params, size_t count)
{
	ARG_UNUSED(script);
	ARG_UNUSED(params);
	ARG_UNUSED(count);

	k_sem_give(&checked);
}

SCRIPT_LISTENER_PARAMS_DEFINE(params_listener, on_params);

static void on_ended(const struct script_report *report)
{
	result = report->result;
	k_sem_give(&checked);
	k_sem_give(&done);
}

SCRIPT_LISTENER_DEFINE(params_ended, NULL, on_ended);

static void start(const char *name, const struct script_param *params, size_t count)
{
	const struct script *script = script_find(name);

	zassert_not_null(script);
	k_sem_reset(&checked);
	k_sem_reset(&done);
	zassert_ok(script_start_params(script, params, count, NULL));
}

static void run(const char *name, const struct script_param *params, size_t count,
		enum script_result expected)
{
	start(name, params, count);
	zassert_ok(k_sem_take(&done, K_SECONDS(1200)), "%s does not end", name);
	zassert_equal(result, expected, "%s: %s", name, script_result_name(result));
}

static void before(void *fixture)
{
	ARG_UNUSED(fixture);

	heater_plant_fail_sensor(false);
	reset_hardware();
	signals_reset();
	tube_insert(0);
	k_msleep(50);
}

ZTEST_SUITE(params, NULL, NULL, before, NULL, NULL);

ZTEST(params, test_limits_fit_the_device)
{
	zassert_true(WARM_MAX * 1000 <= heater_max_target());
	zassert_true(WARM_MIN * 1000 >= heater_min_target());
	zassert_true(VOL_MAX * 1000 <= pump_capacity());
	zassert_true(RATE_MAX * 1000 <= pump_max_rate());
	/* The smallest volume of the complete assay still reaches the detector. */
	zassert_true(FULL_VOL_MIN * 1000 > LARGEST_TUBE_UL, "%d", LARGEST_TUBE_UL);
}

ZTEST(params, test_largest_values)
{
	const struct script_param assay[] = {
		script_param_number("warm", WARM_MAX),
		script_param_number("cold", COLD_MAX),
		script_param_number("volume", VOL_MAX),
		script_param_integer("incubate", LONG_RECORD),
	};
	const struct script_param full[] = {
		script_param_number("warm", WARM_MAX),       script_param_number("cold", COLD_MAX),
		script_param_number("volume", VOL_MAX),      script_param_number("rate", RATE_MAX),
		script_param_integer("record", LONG_RECORD),
	};

	run("assay", assay, ARRAY_SIZE(assay), SCRIPT_DONE);
	before(NULL);
	run("full_assay", full, ARRAY_SIZE(full), SCRIPT_DONE);
}

ZTEST(params, test_smallest_values)
{
	const struct script_param assay[] = {
		script_param_number("warm", WARM_MIN),
		script_param_number("cold", COLD_MIN),
		script_param_number("volume", ASSAY_VOL_MIN),
		script_param_integer("incubate", TIME_MIN),
	};
	const struct script_param full[] = {
		script_param_number("warm", WARM_MIN),       script_param_number("cold", COLD_MIN),
		script_param_number("volume", FULL_VOL_MIN), script_param_number("rate", RATE_MIN),
		script_param_integer("record", TIME_MIN),
	};

	run("assay", assay, ARRAY_SIZE(assay), SCRIPT_DONE);
	before(NULL);
	tube_insert(LARGEST_TUBE_UL);
	run("full_assay", full, ARRAY_SIZE(full), SCRIPT_DONE);
}

/* Each limit is accepted, and a value just beyond it refused. */
ZTEST(params, test_each_limit)
{
	ARRAY_FOR_EACH_PTR(limits, limit) {
		const double accepted[] = {limit->min, limit->max};
		const double refused[] = {limit->min - limit->beyond, limit->max + limit->beyond};

		for (size_t i = 0; i < ARRAY_SIZE(accepted); i++) {
			const struct script_param value =
				script_param_number(limit->name, accepted[i]);

			before(NULL);
			start(limit->script, &value, 1);
			zassert_ok(k_sem_take(&checked, K_SECONDS(10)));
			(void)script_stop();
			zassert_ok(k_sem_take(&done, K_SECONDS(600)));
			zassert_not_equal(result, SCRIPT_REFUSED, "%s: %s = %f", limit->script,
					  limit->name, accepted[i]);
		}
		for (size_t i = 0; i < ARRAY_SIZE(refused); i++) {
			const struct script_param value =
				script_param_number(limit->name, refused[i]);

			before(NULL);
			run(limit->script, &value, 1, SCRIPT_REFUSED);
		}
	}
}
