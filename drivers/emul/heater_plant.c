/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

#define DT_DRV_COMPAT tiac_assay_heater_plant

#include <zephyr/drivers/emul.h>
#include <zephyr/drivers/emul_sensor.h>
#include <zephyr/drivers/gpio/gpio_emul.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/drivers/sensor/generic_emul.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>

#include <bridle_assay/heater_plant.h>

BUILD_ASSERT(DT_NUM_INST_STATUS_OKAY(DT_DRV_COMPAT) == 1, "one heater plant is possible");

#define HEATER DT_INST_PHANDLE(0, heater)
#define ROOM   DT_INST_PROP(0, room_temperature_millicelsius)
#define RATE   DT_INST_PROP(0, heating_rate_millicelsius_per_second)
#define TAU_MS DT_INST_PROP(0, cooling_time_constant_ms)

#define STEP_MS 10

static const struct gpio_dt_spec element = GPIO_DT_SPEC_GET(HEATER, heater_gpios);
static const struct emul *const sensor = EMUL_DT_GET(DT_PHANDLE(HEATER, sensor));

/* In microdegrees, so that one step does not round to zero. */
static int64_t temperature_uc = ROOM * INT64_C(1000);
/* Time of the last step. */
static int64_t last_ticks;

bool heater_plant_element_is_on(void)
{
	int level = gpio_emul_output_get(element.port, element.pin);

	return level == ((element.dt_flags & GPIO_ACTIVE_LOW) ? 0 : 1);
}

static void update_sensor(void)
{
	/* The value is q31 * 2^shift. With shift 8, the range is +-256 °C. */
	q31_t value = (q31_t)((temperature_uc * (1 << 23)) / 1000000);

	(void)emul_sensor_backend_set_channel(
		sensor, (struct sensor_chan_spec){SENSOR_CHAN_AMBIENT_TEMP, 0}, &value, 8);
}

/*
 * The model runs on the system work queue. Its priority is cooperative, so a
 * reader of the sensor cannot see half of a new value.
 */
static void step(struct k_work *work)
{
	int64_t now = k_uptime_ticks();
	/* The model uses the time that passed, not the time that it asked for. */
	int64_t elapsed_us = k_ticks_to_us_floor64(now - last_ticks);

	last_ticks = now;
	k_work_schedule(k_work_delayable_from_work(work),
			K_TIMEOUT_ABS_TICKS(now + k_ms_to_ticks_ceil64(STEP_MS)));

	if (heater_plant_element_is_on()) {
		/* m°C/s * µs = n°C */
		temperature_uc += RATE * elapsed_us / 1000;
	}
	temperature_uc -= (temperature_uc - ROOM * INT64_C(1000)) * elapsed_us / (TAU_MS * 1000LL);
	update_sensor();
}
static K_WORK_DELAYABLE_DEFINE(step_work, step);

int32_t heater_plant_get_temperature(void)
{
	k_sched_lock();

	int32_t temperature_mc = (int32_t)(temperature_uc / 1000);

	k_sched_unlock();

	return temperature_mc;
}

void heater_plant_set_temperature(int32_t temperature_mc)
{
	k_sched_lock();
	temperature_uc = temperature_mc * INT64_C(1000);
	update_sensor();
	k_sched_unlock();
}

void heater_plant_fail_sensor(bool fail)
{
	generic_emul_func_rc(sensor, 0, 0, fail ? -EIO : 0);
}

static int heater_plant_init(void)
{
	update_sensor();
	k_work_schedule(&step_work, K_MSEC(STEP_MS));

	return 0;
}
/* After the sensor, before the heater reads its first value. */
SYS_INIT(heater_plant_init, POST_KERNEL, 99);
