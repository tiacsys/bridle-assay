/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/* Connects the heater to the telemetry. The heater does not know the telemetry. */

#include "heater_observer.h"

void heater_observe(const struct heater_state *state, bool element, bool measured)
{
	ARG_UNUSED(state);
	ARG_UNUSED(element);
	ARG_UNUSED(measured);
}
