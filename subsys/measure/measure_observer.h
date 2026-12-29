/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The measuring service tells one observer about each sample, also without a
 * recording, and about each change of the state, at the time when it happens.
 * The zbus channels are not enough for this: they have only the samples of a
 * recording, the messages come later, and states can be missing.
 */

#ifndef BRIDLE_ASSAY_SUBSYS_MEASURE_MEASURE_OBSERVER_H_
#define BRIDLE_ASSAY_SUBSYS_MEASURE_MEASURE_OBSERVER_H_

#include <stdint.h>

#include <zephyr/toolchain.h>

#include <bridle_assay/measure.h>

/*
 * The service holds its lock. Do not block, and do not call the service. Times
 * are in microseconds since the start of the device.
 */
#ifdef CONFIG_BRIDLE_ASSAY_MEASURE_OBSERVER
/* One value in millivolts for each channel. A missing sample gives no call. */
void measure_observe_sample(uint64_t time_us, const int16_t *values);

/*
 * The activity, the fault or the detector changed at this time. A change of the
 * detector has the time of its sample. If a command comes while the ADC reads
 * this sample, the call for the command is first, with the later time.
 */
void measure_observe_state(uint64_t time_us, const struct measure_state *state);
#else
static inline void measure_observe_sample(uint64_t time_us, const int16_t *values)
{
	ARG_UNUSED(time_us);
	ARG_UNUSED(values);
}

static inline void measure_observe_state(uint64_t time_us, const struct measure_state *state)
{
	ARG_UNUSED(time_us);
	ARG_UNUSED(state);
}
#endif

#endif /* BRIDLE_ASSAY_SUBSYS_MEASURE_MEASURE_OBSERVER_H_ */
