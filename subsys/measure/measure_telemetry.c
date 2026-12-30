/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/* Connects the measuring to the telemetry. The service does not know the telemetry. */

#include <zephyr/devicetree.h>
#include <zephyr/kernel.h>

#include <bridle/telemetry/telemetry.h>

#include <bridle_assay/measure.h>

#include "measure_observer.h"

#define CHANNEL(node, prop, i) TELEMETRY_CHANNEL(DT_PROP_BY_IDX(node, prop, i), "mV", 1.0f, 0.0f)

/*
 * The sampling thread wakes up at multiples of the period. So this period is
 * exact, also if it is not a whole number of ticks: the rounding does not add up.
 */
TELEMETRY_GROUP_DEFINE(measure_samples, "measure", TELEMETRY_I16,
		       CONFIG_BRIDLE_ASSAY_MEASURE_PERIOD_MS *USEC_PER_MSEC,
		       DT_FOREACH_PROP_ELEM_SEP(DT_INST(0, tiac_assay_measure), io_channel_names,
						CHANNEL, (,)));

TELEMETRY_STATE_DEFINE(measure_recording, "measure", "recording");
TELEMETRY_STATE_DEFINE(measure_fluid, "measure", "fluid");
TELEMETRY_STATE_DEFINE(measure_fault, "measure", "fault");

static const char *fault_name(enum measure_fault fault)
{
	switch (fault) {
	case MEASURE_FAULT_NONE:
		return "none";
	case MEASURE_FAULT_ADC:
		return "ADC failure";
	default:
		return "device not ready";
	}
}

/* These functions are short and never wait, thus they can run under the lock. */
void measure_observe_sample(uint64_t time_us, const int16_t *values)
{
	telemetry_samples(&measure_samples, time_us, values, 1);
}

void measure_observe_state(uint64_t time_us, const struct measure_state *state)
{
	telemetry_state_set(&measure_recording, time_us,
			    telemetry_boolean(state->activity == MEASURE_RECORDING));
	telemetry_state_set(&measure_fluid, time_us, telemetry_boolean(state->fluid));
	telemetry_state_set(&measure_fault, time_us, telemetry_text(fault_name(state->fault)));
}
