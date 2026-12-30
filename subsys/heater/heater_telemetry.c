/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/* Connects the heater to the telemetry. The heater does not know the telemetry. */

#include <zephyr/kernel.h>

#include <bridle/telemetry/telemetry.h>

#include <bridle_assay/heater.h>

#include "heater_observer.h"

/*
 * The control waits for the period after each step. The kernel rounds a wait up to
 * whole ticks, and adds one tick.
 */
#define PERIOD_TICKS                                                                               \
	(DIV_ROUND_UP((uint64_t)CONFIG_BRIDLE_ASSAY_HEATER_PERIOD_MS *                             \
			      CONFIG_SYS_CLOCK_TICKS_PER_SEC,                                      \
		      MSEC_PER_SEC) +                                                              \
	 1)
#define PERIOD_US ((uint32_t)(PERIOD_TICKS * USEC_PER_SEC / CONFIG_SYS_CLOCK_TICKS_PER_SEC))

TELEMETRY_GROUP_DEFINE(heater_samples, "heater", TELEMETRY_I32, PERIOD_US,
		       TELEMETRY_CHANNEL("temperature", "°C", 0.001f, 0.0f),
		       TELEMETRY_CHANNEL("element", "", 1.0f, 0.0f));

TELEMETRY_STATE_DEFINE(heater_state_text, "heater", "state");
TELEMETRY_STATE_DEFINE(heater_target, "heater", "target");
TELEMETRY_STATE_DEFINE(heater_fault, "heater", "fault");

static const char *fault_name(enum heater_fault fault)
{
	switch (fault) {
	case HEATER_FAULT_NONE:
		return "none";
	case HEATER_FAULT_SENSOR:
		return "sensor failure";
	case HEATER_FAULT_OVERTEMPERATURE:
		return "above the limit";
	default:
		return "device not ready";
	}
}

/* All of these functions are short and never wait, thus they can run under the lock. */
void heater_observe(const struct heater_state *state, bool element, bool measured)
{
	static bool last_element;
	uint64_t now = telemetry_now();
	const char *text = !state->on ? "off" : state->reached ? "holding" : "heating";

	/*
	 * A sensor failure and heater_off() switch the element off without a new
	 * temperature. Repeat the old one, because no other sample can follow.
	 */
	if (measured || element != last_element) {
		const int32_t sample[] = {state->temperature_mc, element};

		telemetry_samples(&heater_samples, now, sample, 1);
		last_element = element;
	}
	telemetry_state_set(&heater_target, now,
			    state->on ? telemetry_real((float)state->target_mc / 1000)
				      : telemetry_null());
	telemetry_state_set(&heater_fault, now, telemetry_text(fault_name(state->fault)));
	telemetry_state_set(&heater_state_text, now, telemetry_text(text));
}
