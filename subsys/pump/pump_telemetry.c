/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/* Connects the pump to the telemetry. The pump does not know the telemetry. */

#include <zephyr/kernel.h>

#include <bridle/telemetry/telemetry.h>

#include <bridle_assay/pump.h>

#include "pump_observer.h"

/* A timer rounds its period up to whole ticks. */
#define PERIOD_TICKS                                                                               \
	DIV_ROUND_UP((uint64_t)CONFIG_BRIDLE_ASSAY_PUMP_TELEMETRY_PERIOD_MS                        \
			     *CONFIG_SYS_CLOCK_TICKS_PER_SEC,                                      \
		     MSEC_PER_SEC)
#define PERIOD_US ((uint32_t)(PERIOD_TICKS * USEC_PER_SEC / CONFIG_SYS_CLOCK_TICKS_PER_SEC))

/* The lock in sample() needs this. */
BUILD_ASSERT(!IS_ENABLED(CONFIG_SMP), "the telemetry of the pump supports one CPU");

TELEMETRY_GROUP_DEFINE(pump_samples, "pump", TELEMETRY_I32, PERIOD_US,
		       TELEMETRY_CHANNEL("volume", "ml", 0.001f, 0.0f));

TELEMETRY_STATE_DEFINE(pump_state_text, "pump", "state");
TELEMETRY_STATE_DEFINE(pump_homed, "pump", "homed");
TELEMETRY_STATE_DEFINE(pump_fault, "pump", "fault");

static const char *const activities[] = {
	[PUMP_IDLE] = "idle",
	[PUMP_HOMING] = "homing",
	[PUMP_MOVING] = "moving",
};

static const char *fault_name(enum pump_fault fault)
{
	switch (fault) {
	case PUMP_FAULT_NONE:
		return "none";
	case PUMP_FAULT_END_SWITCH:
		return "end switch";
	case PUMP_FAULT_HOMING:
		return "homing failed";
	case PUMP_FAULT_MOTOR:
		return "motor failure";
	default:
		return "device not ready";
	}
}

/* In the interrupt of the timer, while the pump moves a volume */
static void sample(struct k_timer *timer)
{
	struct pump_state state;
	unsigned int key;

	ARG_UNUSED(timer);

	/*
	 * An interrupt with a higher priority can call pump_stop(). It must not come
	 * between these lines: its last sample would arrive before this older one.
	 */
	key = irq_lock();
	/* This reads the position of the motor now. */
	pump_get(&state);
	if (state.activity == PUMP_MOVING) {
		telemetry_samples(&pump_samples, telemetry_now(), &state.volume_ul, 1);
	}
	irq_unlock(key);
}

static K_TIMER_DEFINE(sample_timer, sample, NULL);

/*
 * All of these functions are short and never wait, thus they can run under the
 * lock. The lock keeps the timer interrupt away, so the samples stay in order.
 */
void pump_observe(const struct pump_state *state)
{
	static enum pump_activity activity;
	static int32_t volume_ul;
	uint64_t now = telemetry_now();
	bool starts = state->activity != activity;
	/* A fault clears "homed", but the volume where the move stopped is still known. */
	bool known = state->homed || activity == PUMP_MOVING;

	if (state->activity == PUMP_MOVING && starts) {
		k_timer_start(&sample_timer, K_TICKS(PERIOD_TICKS), K_TICKS(PERIOD_TICKS));
	} else if (state->activity != PUMP_MOVING) {
		k_timer_stop(&sample_timer);
	}

	/* The first and the last volume. A stopped move corrects the last one, see settle(). */
	if (state->activity != PUMP_HOMING && known && (starts || state->volume_ul != volume_ul)) {
		telemetry_samples(&pump_samples, now, &state->volume_ul, 1);
		volume_ul = state->volume_ul;
	}
	activity = state->activity;

	telemetry_state_set(&pump_homed, now, telemetry_boolean(state->homed));
	telemetry_state_set(&pump_fault, now, telemetry_text(fault_name(state->fault)));
	telemetry_state_set(&pump_state_text, now, telemetry_text(activities[state->activity]));
}
