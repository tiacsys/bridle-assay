/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

#define DT_DRV_COMPAT tiac_assay_syringe

#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/gpio/gpio_emul.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>

#include <bridle_assay/syringe.h>

BUILD_ASSERT(DT_NUM_INST_STATUS_OKAY(DT_DRV_COMPAT) == 1, "one syringe is possible");

#define PUMP    DT_INST_PHANDLE(0, pump)
#define STEPPER DT_PHANDLE(PUMP, stepper)

#define CAPACITY     DT_PROP(PUMP, syringe_microliter)
#define STEPS_PER_ML DT_PROP(PUMP, microsteps_per_milliliter)
#define DISTANCE     DT_PROP(PUMP, switch_distance_microliter)
#define INVERTED     DT_PROP(STEPPER, invert_direction)

static const struct gpio_dt_spec step_pin = GPIO_DT_SPEC_GET(STEPPER, step_gpios);
static const struct gpio_dt_spec dir_pin = GPIO_DT_SPEC_GET(STEPPER, dir_gpios);
static const struct gpio_dt_spec empty_switch = GPIO_DT_SPEC_GET(PUMP, empty_gpios);
static const struct gpio_dt_spec full_switch = GPIO_DT_SPEC_GET(PUMP, full_gpios);

/* In steps from the empty syringe. */
static int32_t position;
static int32_t empty_at;
static int32_t full_at;
static bool overrun;
static bool step_level;
static void (*push_callback)(void);

static int32_t to_steps(int32_t volume_ul)
{
	int64_t steps = DIV_ROUND_CLOSEST((int64_t)volume_ul * STEPS_PER_ML, 1000);

	return CLAMP(steps, INT32_MIN, INT32_MAX);
}

static void update_switches(void)
{
	(void)gpio_emul_input_set(empty_switch.port, empty_switch.pin, position <= empty_at);
	(void)gpio_emul_input_set(full_switch.port, full_switch.pin, position >= full_at);
}

/* Runs inside each write of the step pin. */
static void on_step_pin(const struct device *port, struct gpio_callback *callback, uint32_t pins)
{
	bool level = gpio_emul_output_get(port, step_pin.pin) > 0;
	bool rising = level && !step_level;

	ARG_UNUSED(callback);
	ARG_UNUSED(pins);

	/* First: a switch can stop the motor, which writes the pin again. */
	step_level = level;

	if (rising) {
		bool positive = (gpio_emul_output_get(dir_pin.port, dir_pin.pin) > 0) != INVERTED;

		bool pushes = !positive && position > 0;

		position += positive ? 1 : -1;
		if (position < to_steps(-2 * DISTANCE) ||
		    position > to_steps(CAPACITY + 2 * DISTANCE)) {
			overrun = true;
		}
		update_switches();
		if (pushes && push_callback != NULL) {
			push_callback();
		}
	}
}

int32_t syringe_get_volume(void)
{
	return (int32_t)DIV_ROUND_CLOSEST((int64_t)position * 1000, STEPS_PER_ML);
}

int32_t syringe_get_steps(void)
{
	return position;
}

void syringe_set_volume(int32_t volume_ul)
{
	position = to_steps(volume_ul);
	overrun = false;
	update_switches();
}

void syringe_set_switches(int32_t empty_at_ul, int32_t full_at_ul)
{
	empty_at = to_steps(empty_at_ul);
	full_at = to_steps(full_at_ul);
	update_switches();
}

void syringe_reset_switches(void)
{
	syringe_set_switches(-DISTANCE, CAPACITY + DISTANCE);
}

bool syringe_overrun(void)
{
	return overrun;
}

void syringe_on_push(void (*pushed)(void))
{
	push_callback = pushed;
}

static int syringe_init(void)
{
	static struct gpio_callback callback;

	gpio_init_callback(&callback, on_step_pin, BIT(step_pin.pin));
	if (gpio_add_callback(step_pin.port, &callback) != 0) {
		return -EIO;
	}

	position = to_steps(DT_INST_PROP(0, initial_microliter));
	syringe_reset_switches();

	return 0;
}
/* After the pump, which makes the switch pins inputs. */
SYS_INIT(syringe_init, APPLICATION, 99);
