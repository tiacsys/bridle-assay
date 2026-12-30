/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The pump tells one observer about each start and each end of a command, at
 * the time when it happens. The zbus channel is not enough for this: its
 * messages come later, and states can be missing.
 */

#ifndef BRIDLE_ASSAY_SUBSYS_PUMP_PUMP_OBSERVER_H_
#define BRIDLE_ASSAY_SUBSYS_PUMP_PUMP_OBSERVER_H_

#include <zephyr/toolchain.h>

#include <bridle_assay/pump.h>

#ifdef CONFIG_BRIDLE_ASSAY_PUMP_OBSERVER
/* The pump holds its lock. Do not block, and do not call the pump. */
void pump_observe(const struct pump_state *state);
#else
static inline void pump_observe(const struct pump_state *state)
{
	ARG_UNUSED(state);
}
#endif

#endif /* BRIDLE_ASSAY_SUBSYS_PUMP_PUMP_OBSERVER_H_ */
