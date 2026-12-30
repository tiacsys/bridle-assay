/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The heater tells one observer about each measurement and each change, at the
 * time when it happens. The zbus channel is not enough for this: its messages
 * come later, and states can be missing.
 */

#ifndef BRIDLE_ASSAY_SUBSYS_HEATER_HEATER_OBSERVER_H_
#define BRIDLE_ASSAY_SUBSYS_HEATER_HEATER_OBSERVER_H_

#include <stdbool.h>

#include <zephyr/toolchain.h>

#include <bridle_assay/heater.h>

#ifdef CONFIG_BRIDLE_ASSAY_HEATER_OBSERVER
/*
 * The heater holds its lock. Do not block, and do not call the heater.
 *
 * element: the heating element has power.
 * measured: the temperature in the state is new.
 */
void heater_observe(const struct heater_state *state, bool element, bool measured);
#else
static inline void heater_observe(const struct heater_state *state, bool element, bool measured)
{
	ARG_UNUSED(state);
	ARG_UNUSED(element);
	ARG_UNUSED(measured);
}
#endif

#endif /* BRIDLE_ASSAY_SUBSYS_HEATER_HEATER_OBSERVER_H_ */
