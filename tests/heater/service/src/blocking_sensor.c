/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

#define DT_DRV_COMPAT vnd_blocking_sensor

#include <zephyr/device.h>
#include <zephyr/drivers/emul.h>
#include <zephyr/drivers/emul_sensor.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/kernel.h>

#include "blocking_sensor.h"

#if DT_HAS_COMPAT_STATUS_OKAY(DT_DRV_COMPAT)

#define BEHIND DT_INST_PHANDLE(0, sensor)

static const struct device *const behind = DEVICE_DT_GET(BEHIND);
static bool blocked;
static K_SEM_DEFINE(release, 0, 1);

void blocking_sensor_block(bool block)
{
	blocked = block;
	if (!block) {
		k_sem_give(&release);
	}
}

static int fetch(const struct device *dev, enum sensor_channel chan)
{
	ARG_UNUSED(dev);

	if (blocked) {
		k_sem_reset(&release);
		(void)k_sem_take(&release, K_FOREVER);
	}

	return sensor_sample_fetch_chan(behind, chan);
}

static int get(const struct device *dev, enum sensor_channel chan, struct sensor_value *value)
{
	ARG_UNUSED(dev);

	return sensor_channel_get(behind, chan, value);
}

static DEVICE_API(sensor, blocking_sensor_api) = {
	.sample_fetch = fetch,
	.channel_get = get,
};

/* The thermal model sets the temperature through this backend. */
static int set_channel(const struct emul *target, struct sensor_chan_spec chan, const q31_t *value,
		       int8_t shift)
{
	ARG_UNUSED(target);

	return emul_sensor_backend_set_channel(EMUL_DT_GET(BEHIND), chan, value, shift);
}

static const struct emul_sensor_driver_api backend_api = {
	.set_channel = set_channel,
};

static int emul_init(const struct emul *target, const struct device *parent)
{
	ARG_UNUSED(target);
	ARG_UNUSED(parent);

	return 0;
}

/* After the emulated sensor, before the thermal model. */
SENSOR_DEVICE_DT_INST_DEFINE(0, NULL, NULL, NULL, NULL, POST_KERNEL, 95, &blocking_sensor_api);
EMUL_DT_INST_DEFINE(0, emul_init, NULL, NULL, NULL, &backend_api);

#else

void blocking_sensor_block(bool block)
{
	ARG_UNUSED(block);
}

#endif
