/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

#define DT_DRV_COMPAT tiac_assay_heater

#include <stdlib.h>

#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <bridle_assay/heater.h>

#include "heater_observer.h"

LOG_MODULE_REGISTER(heater, CONFIG_BRIDLE_ASSAY_HEATER_LOG_LEVEL);

BUILD_ASSERT(DT_NUM_INST_STATUS_OKAY(DT_DRV_COMPAT) == 1, "one heater is possible");

#define PERIOD_MS       CONFIG_BRIDLE_ASSAY_HEATER_PERIOD_MS
#define MAX_TEMPERATURE DT_INST_PROP(0, max_temperature_millicelsius)
#define MAX_RATE        DT_INST_PROP(0, max_heating_rate_millicelsius_per_second)
#define TOLERANCE       DT_INST_PROP(0, tolerance_millicelsius)

/* Time for the measurement and for the scheduler, on top of the period. */
#define SLACK_MS   25
/* The largest rise between two measurements. */
#define MARGIN     DIV_ROUND_UP(MAX_RATE *(PERIOD_MS + SLACK_MS), 1000)
#define MIN_TARGET DT_INST_PROP(0, min_target_millicelsius)
#define MAX_TARGET (MAX_TEMPERATURE - MARGIN)

BUILD_ASSERT(MIN_TARGET < MAX_TARGET, "no target is possible below max-temperature");
BUILD_ASSERT(TOLERANCE >= MARGIN,
	     "tolerance-millicelsius is less than the rise in one period: "
	     "reduce CONFIG_BRIDLE_ASSAY_HEATER_PERIOD_MS or increase the tolerance");

static const struct gpio_dt_spec element = GPIO_DT_SPEC_INST_GET(0, heater_gpios);
static const struct device *const sensor = DEVICE_DT_GET(DT_INST_PHANDLE(0, sensor));

/*
 * The lock protects the state and the element. Nothing blocks while a thread
 * holds it, so an aborted caller cannot keep it. Only the control thread
 * switches the element on. It decides and switches in one locked section, so it
 * cannot use an old decision after heater_off().
 */
static struct k_spinlock lock;
static struct heater_state state;
static bool power;        /* The element is on. */
static uint32_t settings; /* Number of the last accepted setting. */

static K_SEM_DEFINE(command, 0, 1); /* Wakes the control thread. */
static K_SEM_DEFINE(change, 0, 1);  /* Wakes the publisher thread. */

ZBUS_CHAN_DEFINE(heater_chan, struct heater_state, NULL, NULL, ZBUS_OBSERVERS_EMPTY,
		 ZBUS_MSG_INIT(0));

static bool is_reached(const struct heater_state *s)
{
	return s->on && abs(s->temperature_mc - s->target_mc) <= TOLERANCE;
}

/* Call with the lock. The GPIO driver must not block, see the binding. */
static int switch_element(bool on)
{
	int rc;

	power = on;
	rc = gpio_pin_set_dt(&element, on);
	if (rc != 0) {
		LOG_ERR("cannot switch the heating element");
	}

	return rc;
}

/* Read the sensor and switch the element. Only the control thread calls this. */
static void control_step(void)
{
	struct sensor_value value;
	enum heater_fault fault = HEATER_FAULT_NONE;
	enum heater_fault previous;
	int rc;

	rc = sensor_sample_fetch(sensor);
	if (rc == 0) {
		rc = sensor_channel_get(sensor, SENSOR_CHAN_AMBIENT_TEMP, &value);
	}

	K_SPINLOCK(&lock) {
		if (rc != 0) {
			fault = HEATER_FAULT_SENSOR;
		} else {
			state.temperature_mc = (int32_t)sensor_value_to_milli(&value);
			if (state.temperature_mc > MAX_TEMPERATURE) {
				fault = HEATER_FAULT_OVERTEMPERATURE;
			}
		}

		previous = state.fault;
		state.fault = fault;
		if (fault != HEATER_FAULT_NONE) {
			if (state.on) {
				state.trip = fault;
			}
			state.on = false;
		}

		if (!state.on || state.temperature_mc >= state.target_mc) {
			switch_element(false);
		} else if (state.temperature_mc < state.target_mc - TOLERANCE / 2) {
			switch_element(true);
		} else {
			switch_element(power);
		}
		state.reached = is_reached(&state);
		heater_observe(&state, power, rc == 0);
	}

	if (fault != HEATER_FAULT_NONE && fault != previous) {
		LOG_ERR("%s, heater off",
			fault == HEATER_FAULT_SENSOR ? "sensor failure" : "above the limit");
	}
	k_sem_give(&change);
}

int32_t heater_min_target(void)
{
	return MIN_TARGET;
}

int32_t heater_max_target(void)
{
	return MAX_TARGET;
}

int heater_set_numbered(int32_t target_mc, uint32_t *setting)
{
	int rc = 0;

	if (target_mc < MIN_TARGET || target_mc > MAX_TARGET) {
		return -ERANGE;
	}

	K_SPINLOCK(&lock) {
		if (state.fault != HEATER_FAULT_NONE) {
			rc = -EIO;
		} else {
			state.trip = HEATER_FAULT_NONE;
			state.target_mc = target_mc;
			state.on = true;
			state.reached = is_reached(&state);
			/* The number 0 is never a setting. */
			settings++;
			if (settings == 0) {
				settings++;
			}
			if (setting != NULL) {
				*setting = settings;
			}
			heater_observe(&state, power, false);
		}
	}

	if (rc == 0) {
		k_sem_give(&change);
		k_sem_give(&command);
	}

	return rc;
}

int heater_set(int32_t target_mc)
{
	return heater_set_numbered(target_mc, NULL);
}

/* Call with the lock. */
static int switch_off(void)
{
	int rc = -ENODEV;

	state.on = false;
	state.reached = false;
	state.trip = HEATER_FAULT_NONE;
	/* Here too: the control thread can hang in the sensor driver. */
	if (gpio_is_ready_dt(&element)) {
		rc = switch_element(false);
	}
	heater_observe(&state, power, false);

	return rc;
}

int heater_off(void)
{
	int rc = -ENODEV;

	K_SPINLOCK(&lock) {
		rc = switch_off();
	}

	k_sem_give(&change);
	k_sem_give(&command);

	return rc;
}

int heater_off_setting(uint32_t setting)
{
	int rc = -ESRCH;

	K_SPINLOCK(&lock) {
		if (state.on && setting == settings) {
			rc = switch_off();
		}
	}

	if (rc != -ESRCH) {
		k_sem_give(&change);
		k_sem_give(&command);
	}

	return rc;
}

void heater_get(struct heater_state *out)
{
	K_SPINLOCK(&lock) {
		*out = state;
	}
}

static void control(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	while (true) {
		/* A command ends the wait early. */
		(void)k_sem_take(&command, K_MSEC(PERIOD_MS));
		control_step();
	}
}

static bool same_state(const struct heater_state *a, const struct heater_state *b)
{
	return a->temperature_mc == b->temperature_mc && a->target_mc == b->target_mc &&
	       a->on == b->on && a->reached == b->reached && a->fault == b->fault &&
	       a->trip == b->trip;
}

/*
 * zbus runs the listeners in the thread that publishes, and it can block. This
 * is why neither a command nor the control thread publishes.
 */
static void publish(void *p1, void *p2, void *p3)
{
	struct heater_state published = {0};
	struct heater_state message;

	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	while (true) {
		(void)k_sem_take(&change, K_FOREVER);
		heater_get(&message);
		if (!same_state(&message, &published) &&
		    zbus_chan_pub(&heater_chan, &message, K_FOREVER) == 0) {
			published = message;
		}
	}
}

static K_THREAD_STACK_DEFINE(control_stack, CONFIG_BRIDLE_ASSAY_HEATER_THREAD_STACK_SIZE);
static K_THREAD_STACK_DEFINE(publisher_stack, CONFIG_BRIDLE_ASSAY_HEATER_PUBLISHER_STACK_SIZE);
static struct k_thread control_thread;
static struct k_thread publisher_thread;

static int heater_init(void)
{
	bool ready;

	/* The element first: it must be off, also if the sensor is not ready. */
	ready = gpio_is_ready_dt(&element) &&
		gpio_pin_configure_dt(&element, GPIO_OUTPUT_INACTIVE) == 0;
	ready = ready && device_is_ready(sensor);

	k_thread_create(&publisher_thread, publisher_stack, K_THREAD_STACK_SIZEOF(publisher_stack),
			publish, NULL, NULL, NULL, CONFIG_BRIDLE_ASSAY_HEATER_PUBLISHER_PRIORITY, 0,
			K_NO_WAIT);
	k_thread_name_set(&publisher_thread, "heater_pub");

	if (!ready) {
		LOG_ERR("a device is not ready, heater off");
		state.fault = HEATER_FAULT_DEVICE;
		heater_observe(&state, power, false);
		k_sem_give(&change);
		return -ENODEV;
	}

	/* The state is valid before the first command. */
	control_step();

	k_thread_create(&control_thread, control_stack, K_THREAD_STACK_SIZEOF(control_stack),
			control, NULL, NULL, NULL, CONFIG_BRIDLE_ASSAY_HEATER_THREAD_PRIORITY, 0,
			K_NO_WAIT);
	k_thread_name_set(&control_thread, "heater");

	return 0;
}
SYS_INIT(heater_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
