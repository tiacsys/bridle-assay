/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

#define DT_DRV_COMPAT tiac_assay_signals

#include <stdlib.h>

#include <zephyr/drivers/adc.h>
#include <zephyr/drivers/adc/adc_emul.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>

#include <bridle_assay/signals.h>

BUILD_ASSERT(DT_NUM_INST_STATUS_OKAY(DT_DRV_COMPAT) == 1, "one set of signals is possible");

#define MEASURE       DT_INST_PHANDLE(0, measure)
#define FLUID_CHANNEL DT_PROP(MEASURE, fluid_channel)
#define DRY           DT_INST_PROP(0, dry_millivolt)
#define WET           DT_INST_PROP(0, wet_millivolt)

/* The triangle wave of the other channels. Each one is a quarter behind. */
#define WAVE_PERIOD_MS 20000
#define WAVE_LOW       500
#define WAVE_HIGH      2500

#define SPEC(node, prop, idx) ADC_DT_SPEC_GET_BY_IDX(node, idx),

static const struct adc_dt_spec channels[] = {DT_FOREACH_PROP_ELEM(MEASURE, io_channels, SPEC)};

/* The lock protects the variables below. The ADC reads them in its own thread. */
static struct k_spinlock lock;
static uint8_t fluid;
static uint16_t noise_mv = DT_INST_PROP(0, noise_millivolt);
static uint32_t generator = MAX(DT_INST_PROP(0, noise_seed), 1);
static bool failing;

/* Call with the lock. The generator xorshift32: its state is never 0. */
static int32_t noise(void)
{
	generator ^= generator << 13;
	generator ^= generator >> 17;
	generator ^= generator << 5;

	return (int32_t)(generator % (2U * noise_mv + 1)) - noise_mv;
}

static int32_t wave(size_t channel)
{
	int32_t phase = (int32_t)((k_uptime_get() + channel * WAVE_PERIOD_MS / 4) % WAVE_PERIOD_MS);
	int32_t from_top = abs(phase - WAVE_PERIOD_MS / 2);

	return WAVE_HIGH - (WAVE_HIGH - WAVE_LOW) * from_top / (WAVE_PERIOD_MS / 2);
}

/* The emulated ADC calls this for each conversion. */
static int convert(const struct device *dev, unsigned int id, void *data, uint32_t *millivolt)
{
	size_t channel = (size_t)(uintptr_t)data;
	int rc = 0;

	ARG_UNUSED(dev);
	ARG_UNUSED(id);

	K_SPINLOCK(&lock) {
		int32_t value =
			channel == FLUID_CHANNEL ? DRY + (WET - DRY) * fluid / 100 : wave(channel);

		value += noise();
		*millivolt = MAX(value, 0);
		rc = failing ? -EIO : 0;
	}

	return rc;
}

void signals_set_fluid(uint8_t percent)
{
	K_SPINLOCK(&lock) {
		fluid = MIN(percent, 100);
	}
}

uint8_t signals_get_fluid(void)
{
	return fluid;
}

void signals_set_noise(uint16_t amplitude_mv, uint32_t seed)
{
	K_SPINLOCK(&lock) {
		noise_mv = amplitude_mv;
		generator = MAX(seed, 1);
	}
}

void signals_fail_adc(bool fail)
{
	K_SPINLOCK(&lock) {
		failing = fail;
	}
}

void signals_reset(void)
{
	signals_set_fluid(0);
	signals_set_noise(DT_INST_PROP(0, noise_millivolt), DT_INST_PROP(0, noise_seed));
	signals_fail_adc(false);

	/* A test can have its own voltages on a channel. */
	ARRAY_FOR_EACH(channels, i) {
		(void)adc_emul_value_func_set(channels[i].dev, channels[i].channel_id, convert,
					      (void *)(uintptr_t)i);
	}
}

static int signals_init(void)
{
	signals_reset();

	return 0;
}
/* After the ADC, before the first sample. */
SYS_INIT(signals_init, POST_KERNEL, 99);
