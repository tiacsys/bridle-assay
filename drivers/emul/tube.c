/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

#define DT_DRV_COMPAT tiac_assay_tube

#include <zephyr/init.h>
#include <zephyr/kernel.h>

#include <bridle_assay/signals.h>
#include <bridle_assay/syringe.h>
#include <bridle_assay/tube.h>

BUILD_ASSERT(DT_NUM_INST_STATUS_OKAY(DT_DRV_COMPAT) == 1, "one tube is possible");

#define STEPS_PER_ML                                                                               \
	DT_PROP(DT_PHANDLE(DT_INST_PHANDLE(0, syringe), pump), microsteps_per_milliliter)
#define VOLUME   DT_INST_PROP(0, volume_microliter)
#define DETECTOR DT_INST_PROP(0, detector_microliter)

BUILD_ASSERT(VOLUME > 0 && DETECTOR > 0);

/* The lock protects the variables below. The steps come from an interrupt. */
static struct k_spinlock lock;
static uint32_t volume = VOLUME;
static uint32_t content_steps;
static uint8_t at_detector; /* Percent. */

/* Call with the lock. */
static uint32_t content(void)
{
	return (uint32_t)((uint64_t)content_steps * 1000 / STEPS_PER_ML);
}

/*
 * Call with the lock. Only after a change, so that the shell command "signals
 * fluid" keeps its value while the pump stands.
 */
static void update_detector(void)
{
	uint32_t beyond = content() > volume ? content() - volume : 0;
	uint8_t percent = (uint8_t)MIN((uint64_t)beyond * 100 / DETECTOR, 100);

	if (percent != at_detector) {
		at_detector = percent;
		signals_set_fluid(percent);
	}
}

static void on_push(void)
{
	K_SPINLOCK(&lock) {
		content_steps++;
		update_detector();
	}
}

/*
 * The volume from devicetree, a little more or less. The time of the command
 * makes the difference. So the first tube after the start is always the same.
 */
static uint32_t varied_volume(void)
{
	static uint32_t generator = 1;
	uint32_t range = VOLUME * CONFIG_BRIDLE_ASSAY_TUBE_VARIATION_PERCENT / 100;

	generator = generator * 1664525 + 1013904223 + k_cycle_get_32();

	/* The upper bits: the lower ones of this generator are not random. */
	return VOLUME - range + (generator >> 16) % (2 * range + 1);
}

void tube_insert(uint32_t volume_ul)
{
	K_SPINLOCK(&lock) {
		volume = volume_ul != 0 ? volume_ul : varied_volume();
		content_steps = 0;
		at_detector = 0;
		signals_set_fluid(0);
	}
}

uint32_t tube_volume(void)
{
	return volume;
}

uint32_t tube_content(void)
{
	uint32_t content_ul = 0;

	K_SPINLOCK(&lock) {
		content_ul = content();
	}

	return content_ul;
}

static int tube_init(void)
{
	tube_insert(0);
	syringe_on_push(on_push);

	return 0;
}
SYS_INIT(tube_init, APPLICATION, 99);
