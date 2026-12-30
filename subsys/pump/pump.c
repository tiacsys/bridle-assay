/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

#define DT_DRV_COMPAT tiac_assay_pump

#include <stdlib.h>

#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/stepper/stepper_ctrl.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <bridle_assay/pump.h>

#include "pump_observer.h"

LOG_MODULE_REGISTER(pump, CONFIG_BRIDLE_ASSAY_PUMP_LOG_LEVEL);

BUILD_ASSERT(DT_NUM_INST_STATUS_OKAY(DT_DRV_COMPAT) == 1, "one pump is possible");

#define CAPACITY     DT_INST_PROP(0, syringe_microliter)
#define STEPS_PER_ML DT_INST_PROP(0, microsteps_per_milliliter)
#define MAX_RATE     DT_INST_PROP(0, max_flow_rate_microliter_per_second)
#define HOMING_RATE  DT_INST_PROP_OR(0, homing_flow_rate_microliter_per_second, MAX_RATE)
#define DISTANCE     DT_INST_PROP(0, switch_distance_microliter)

/* How often the control thread looks at a running command. */
#define PERIOD_MS 100

/* A movement that takes this much longer than planned is a motor failure. */
#define MARGIN_PERCENT 10
#define MARGIN_MS      500

/* How many results of commands the pump remembers. */
#define HISTORY 8

#define STEPS(ul) ((int32_t)DIV_ROUND_CLOSEST((int64_t)(ul) * STEPS_PER_ML, 1000))

BUILD_ASSERT(CAPACITY > 0 && DISTANCE > 0 && STEPS_PER_ML > 0 && MAX_RATE > 0);
BUILD_ASSERT(HOMING_RATE > 0 && HOMING_RATE <= MAX_RATE);
BUILD_ASSERT((int64_t)(CAPACITY + 4 * DISTANCE) * STEPS_PER_ML / 1000 < INT32_MAX);
BUILD_ASSERT((int64_t)DISTANCE *STEPS_PER_ML >= 1000, "the switch distance is below one step");

/* The bits of switch_hits. */
#define EMPTY_HIT BIT(0)
#define FULL_HIT  BIT(1)

enum homing_step {
	BACK_OFF, /* Leave the empty switch, if it is closed at the start. */
	SEEK,     /* Move to the empty switch. */
	RETURN,   /* Move to volume 0. */
};

static const struct device *const stepper = DEVICE_DT_GET(DT_INST_PHANDLE(0, stepper));
static const struct gpio_dt_spec empty_switch = GPIO_DT_SPEC_INST_GET(0, empty_gpios);
static const struct gpio_dt_spec full_switch = GPIO_DT_SPEC_INST_GET(0, full_gpios);

/*
 * The lock protects the variables below and the start of each movement. Nothing
 * blocks while a thread holds it, so an aborted caller cannot keep it. A
 * movement starts and pump_stop() stops under this lock, so no thread can act
 * on an old decision.
 */
static struct k_spinlock lock;
static struct pump_state state;
static enum homing_step homing_step;
static int32_t goal;      /* Position at the end of the movement, in steps. */
static int32_t start_ul;  /* Volume before the move. */
static int32_t target_ul; /* Volume after the move. */

static int64_t deadline;    /* When the movement must have ended. */
static bool position_known; /* A good homing, and no fault since then. */
static bool settling;       /* The volume of a stopped move is not final. */
static uint8_t results[HISTORY];

/* The switch interrupts use these without the lock. */
static atomic_t switch_hits;
static atomic_t closed_at_start; /* Switches that the movement leaves. */

static K_SEM_DEFINE(command, 0, 1); /* Wakes the control thread. */
static K_SEM_DEFINE(change, 0, 1);  /* Wakes the publisher thread. */

ZBUS_CHAN_DEFINE(pump_chan, struct pump_state, NULL, NULL, ZBUS_OBSERVERS_EMPTY, ZBUS_MSG_INIT(0));

/*
 * A closed switch stops the motor here, without any thread. Stop only: this
 * can run inside a call that holds the lock.
 *
 * A switch that was closed at the start of the movement is not looked at: the
 * plunger leaves it, and it can bounce.
 */
static void on_switch(const struct device *port, struct gpio_callback *callback, uint32_t pins)
{
	atomic_val_t hits = 0;

	ARG_UNUSED(callback);

	if (port == empty_switch.port && (pins & BIT(empty_switch.pin)) != 0) {
		hits |= EMPTY_HIT;
	}
	if (port == full_switch.port && (pins & BIT(full_switch.pin)) != 0) {
		hits |= FULL_HIT;
	}
	hits &= ~atomic_get(&closed_at_start);
	if (hits == 0) {
		return;
	}

	/* The bit first: who sees the motor stand also sees why. */
	atomic_or(&switch_hits, hits);
	(void)stepper_ctrl_stop(stepper);
	k_sem_give(&command);
}

static void on_stepper(const struct device *dev, const enum stepper_ctrl_event event,
		       void *user_data)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(event);
	ARG_UNUSED(user_data);

	/* The control thread reads the driver. An old event does no harm. */
	k_sem_give(&command);
}

/* Call with the lock. */
static void set_volume_from_driver(void)
{
	int32_t steps;

	if (stepper_ctrl_get_actual_position(stepper, &steps) == 0) {
		state.volume_ul = (int32_t)DIV_ROUND_CLOSEST((int64_t)steps * 1000, STEPS_PER_ML);
		state.moved_ul = state.volume_ul - start_ul;
	}
}

/* Call with the lock. The volume of a running move comes from the driver. */
static void read_volume(void)
{
	if (state.activity == PUMP_MOVING) {
		set_volume_from_driver();
	}
}

/* Call with the lock. The number 0 is never a command. */
static void next_command(void)
{
	state.command++;
	if (state.command == 0) {
		state.command++;
	}
}

/* Call with the lock. */
static void end_command(enum pump_result result)
{
	state.activity = PUMP_IDLE;
	state.finished = result == PUMP_FINISHED;
	state.ended = state.command;
	state.result = result;
	results[state.command % HISTORY] = result;
	pump_observe(&state);
}

/* Call with the lock. The position is not reliable after a fault. */
static void fail(enum pump_fault fault)
{
	(void)stepper_ctrl_stop(stepper);
	read_volume();
	state.homed = false;
	state.fault = fault;
	position_known = false;
	end_command(PUMP_FAILED);
	LOG_ERR("%s, pump stopped", fault == PUMP_FAULT_END_SWITCH ? "end switch"
				    : fault == PUMP_FAULT_HOMING   ? "homing failed"
								   : "motor failure");
}

/*
 * Call with the lock. The interrupt of the step timer can be pending while
 * pump_stop() holds the lock. It then makes one more step edge, which the
 * driver has not counted yet. A later stop counts it.
 */
static void settle(void)
{
	if (settling) {
		settling = false;
		(void)stepper_ctrl_stop(stepper);
		set_volume_from_driver();
		pump_observe(&state);
	}
}

/* Call with the lock. Start a movement to a position in steps. */
static bool start_movement(int32_t to, uint32_t rate_ul_per_s)
{
	uint64_t interval_ns;
	int64_t duration_ms;
	atomic_val_t closed;
	int32_t from;

	/* Counts a step edge that a late timer interrupt left, see settle(). */
	(void)stepper_ctrl_stop(stepper);
	goal = to;

	if (stepper_ctrl_get_actual_position(stepper, &from) != 0) {
		fail(PUMP_FAULT_MOTOR);
		return false;
	}
	if (to == from) {
		return true;
	}

	/* A closed switch gives no new interrupt: look before the start. */
	if (gpio_pin_get_dt(to > from ? &full_switch : &empty_switch) != 0) {
		fail(PUMP_FAULT_END_SWITCH);
		return false;
	}

	closed = (gpio_pin_get_dt(&empty_switch) != 0 ? EMPTY_HIT : 0) |
		 (gpio_pin_get_dt(&full_switch) != 0 ? FULL_HIT : 0);
	atomic_set(&closed_at_start, closed);
	atomic_clear(&switch_hits);

	interval_ns =
		DIV_ROUND_CLOSEST(UINT64_C(1000000000000), (uint64_t)rate_ul_per_s * STEPS_PER_ML);
	duration_ms = (int64_t)(llabs((int64_t)to - from) * interval_ns / NSEC_PER_MSEC);
	deadline = k_uptime_get() + duration_ms + duration_ms * MARGIN_PERCENT / 100 + MARGIN_MS;

	if (stepper_ctrl_set_microstep_interval(stepper, interval_ns) != 0 ||
	    stepper_ctrl_move_by(stepper, to - from) != 0 ||
	    /*
	     * Again after the start: Zephyr's CMSDK timer drivers switch their
	     * interrupt off in counter_start(), and no step would follow.
	     */
	    stepper_ctrl_set_microstep_interval(stepper, interval_ns) != 0) {
		fail(PUMP_FAULT_MOTOR);
		return false;
	}

	return true;
}

/* Call with the lock. Begin the homing step, which homing_step names. */
static void start_homing_step(void)
{
	int32_t from = 0;

	int32_t travel;

	(void)stepper_ctrl_stop(stepper);
	(void)stepper_ctrl_get_actual_position(stepper, &from);

	switch (homing_step) {
	case BACK_OFF:
		(void)start_movement(from + STEPS(2 * DISTANCE), HOMING_RATE);
		break;
	case SEEK:
		/*
		 * If the switch never closes, the plunger must not go far. With a
		 * known position, stop soon after the switch. Without, allow the
		 * way from the full switch, and a little more.
		 */
		travel = position_known
				 ? from + STEPS(DISTANCE) + STEPS(DISTANCE) / 2
				 : STEPS(CAPACITY) + 2 * STEPS(DISTANCE) + STEPS(DISTANCE) / 4 + 1;
		(void)start_movement(from - travel, HOMING_RATE);
		break;
	case RETURN:
		if (stepper_ctrl_set_reference_position(stepper, -STEPS(DISTANCE)) != 0) {
			fail(PUMP_FAULT_MOTOR);
			break;
		}
		(void)start_movement(0, HOMING_RATE);
		break;
	}
}

/* Call with the lock. A homing step ended. */
static void next_homing_step(atomic_val_t hits, bool at_goal)
{
	if ((hits & FULL_HIT) != 0 || (homing_step == RETURN && hits != 0)) {
		fail(PUMP_FAULT_END_SWITCH);
	} else if (homing_step == SEEK) {
		if ((hits & EMPTY_HIT) == 0) {
			fail(at_goal ? PUMP_FAULT_HOMING : PUMP_FAULT_MOTOR);
		} else {
			homing_step = RETURN;
			start_homing_step();
		}
	} else if (!at_goal) {
		fail(PUMP_FAULT_MOTOR);
	} else if (homing_step == BACK_OFF) {
		if (gpio_pin_get_dt(&empty_switch) != 0) {
			fail(PUMP_FAULT_HOMING);
		} else {
			homing_step = SEEK;
			start_homing_step();
		}
	} else {
		state.homed = true;
		state.volume_ul = 0;
		position_known = true;
		end_command(PUMP_FINISHED);
	}
}

/* Call with the lock. Act if the movement ended. */
static void update(void)
{
	atomic_val_t hits;
	int32_t steps;
	bool moving;

	while (state.activity != PUMP_IDLE) {
		/* The motor first, the switches second, see on_switch(). */
		if (stepper_ctrl_is_moving(stepper, &moving) != 0) {
			fail(PUMP_FAULT_MOTOR);
			return;
		}
		hits = atomic_get(&switch_hits);
		if (moving && hits == 0) {
			if (k_uptime_get() > deadline) {
				fail(PUMP_FAULT_MOTOR);
				return;
			}
			read_volume();
			return;
		}
		if (stepper_ctrl_get_actual_position(stepper, &steps) != 0) {
			fail(PUMP_FAULT_MOTOR);
			return;
		}

		if (state.activity == PUMP_HOMING) {
			/* Starts the next step, which the loop looks at. */
			next_homing_step(hits, steps == goal);
			continue;
		}

		if (hits != 0) {
			fail(PUMP_FAULT_END_SWITCH);
		} else if (steps != goal) {
			fail(PUMP_FAULT_MOTOR);
		} else {
			/* Exactly the commanded volume, so nothing adds up. */
			state.volume_ul = target_ul;
			state.moved_ul = target_ul - start_ul;
			end_command(PUMP_FINISHED);
		}
	}
}

int32_t pump_capacity(void)
{
	return CAPACITY;
}

uint32_t pump_max_rate(void)
{
	return MAX_RATE;
}

static void wake_threads(void)
{
	k_sem_give(&change);
	k_sem_give(&command);
}

int pump_home(uint32_t *number)
{
	int rc = 0;

	K_SPINLOCK(&lock) {
		settle();
		update();
		if (state.fault == PUMP_FAULT_DEVICE) {
			rc = -ENODEV;
		} else if (state.activity != PUMP_IDLE) {
			rc = -EBUSY;
		} else {
			next_command();
			if (number != NULL) {
				*number = state.command;
			}
			state.activity = PUMP_HOMING;
			state.homed = false;
			state.finished = false;
			state.moved_ul = 0;
			state.fault = PUMP_FAULT_NONE;
			pump_observe(&state);
			homing_step = gpio_pin_get_dt(&empty_switch) != 0 ? BACK_OFF : SEEK;
			start_homing_step();
			update();
		}
	}

	if (rc == 0) {
		wake_threads();
	}

	return rc;
}

int pump_move(int32_t volume_ul, uint32_t rate_ul_per_s, uint32_t *number)
{
	int rc = 0;

	if (rate_ul_per_s == 0 || rate_ul_per_s > MAX_RATE) {
		return -EINVAL;
	}

	K_SPINLOCK(&lock) {
		int64_t after;

		settle();
		update();
		after = (int64_t)state.volume_ul + volume_ul;

		if (state.fault == PUMP_FAULT_DEVICE) {
			rc = -ENODEV;
		} else if (state.activity != PUMP_IDLE) {
			rc = -EBUSY;
		} else if (state.fault != PUMP_FAULT_NONE) {
			rc = -EIO;
		} else if (!state.homed) {
			rc = -EPERM;
		} else if (after < 0 || after > CAPACITY) {
			rc = -ERANGE;
		} else {
			next_command();
			state.activity = PUMP_MOVING;
			state.finished = false;
			state.moved_ul = 0;
			start_ul = state.volume_ul;
			target_ul = (int32_t)after;
			pump_observe(&state);
			if (start_movement(STEPS(target_ul), rate_ul_per_s)) {
				if (number != NULL) {
					*number = state.command;
				}
				update();
			} else {
				rc = -EIO;
			}
		}
	}

	if (rc == 0 || rc == -EIO) {
		wake_threads();
	}

	return rc;
}

enum pump_result pump_command_result(uint32_t number)
{
	enum pump_result result = PUMP_UNKNOWN;

	K_SPINLOCK(&lock) {
		/* Also false for a number that no command has yet. */
		if (number != 0 && state.command - number < HISTORY) {
			result = number == state.command && state.activity != PUMP_IDLE
					 ? PUMP_RUNNING
					 : (enum pump_result)results[number % HISTORY];
		}
	}

	return result;
}

/* Call with the lock, after update(). */
static int stop(void)
{
	int rc = -ENODEV;

	if (state.fault != PUMP_FAULT_DEVICE) {
		rc = stepper_ctrl_stop(stepper);
		if (rc != 0) {
			fail(PUMP_FAULT_MOTOR);
			return rc;
		}
	}
	if (state.activity != PUMP_IDLE) {
		if (state.activity == PUMP_MOVING) {
			set_volume_from_driver();
			settling = true;
		}
		end_command(PUMP_STOPPED);
	}

	return rc;
}

int pump_stop(void)
{
	int rc = -ENODEV;

	K_SPINLOCK(&lock) {
		/* A movement that ended already counts as ended. */
		update();
		rc = stop();
	}

	wake_threads();

	return rc;
}

int pump_stop_command(uint32_t number)
{
	int rc = -ESRCH;

	K_SPINLOCK(&lock) {
		update();
		if (state.activity != PUMP_IDLE && state.command == number) {
			rc = stop();
		}
	}

	wake_threads();

	return rc;
}

void pump_get(struct pump_state *out)
{
	K_SPINLOCK(&lock) {
		read_volume();
		*out = state;
	}
}

static void control(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	while (true) {
		(void)k_sem_take(&command, K_MSEC(PERIOD_MS));
		K_SPINLOCK(&lock) {
			/* A thread runs: a pending interrupt is done by now. */
			settle();
			update();
		}
		k_sem_give(&change);
	}
}

static bool same_state(const struct pump_state *a, const struct pump_state *b)
{
	return a->activity == b->activity && a->homed == b->homed && a->finished == b->finished &&
	       a->volume_ul == b->volume_ul && a->moved_ul == b->moved_ul && a->fault == b->fault &&
	       a->command == b->command && a->ended == b->ended && a->result == b->result;
}

/*
 * zbus runs the listeners in the thread that publishes, and it can block. This
 * is why neither a command nor the control thread publishes.
 */
static void publish(void *p1, void *p2, void *p3)
{
	struct pump_state published = {0};
	struct pump_state message;

	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	while (true) {
		(void)k_sem_take(&change, K_FOREVER);
		pump_get(&message);
		if (!same_state(&message, &published) &&
		    zbus_chan_pub(&pump_chan, &message, K_FOREVER) == 0) {
			published = message;
		}
	}
}

static bool init_switch(const struct gpio_dt_spec *spec, struct gpio_callback *callback)
{
	if (!gpio_is_ready_dt(spec) || gpio_pin_configure_dt(spec, GPIO_INPUT) != 0) {
		return false;
	}
	gpio_init_callback(callback, on_switch, BIT(spec->pin));

	return gpio_add_callback_dt(spec, callback) == 0 &&
	       gpio_pin_interrupt_configure_dt(spec, GPIO_INT_EDGE_TO_ACTIVE) == 0;
}

static K_THREAD_STACK_DEFINE(control_stack, CONFIG_BRIDLE_ASSAY_PUMP_THREAD_STACK_SIZE);
static K_THREAD_STACK_DEFINE(publisher_stack, CONFIG_BRIDLE_ASSAY_PUMP_PUBLISHER_STACK_SIZE);
static struct k_thread control_thread;
static struct k_thread publisher_thread;

static int pump_init(void)
{
	static struct gpio_callback empty_callback;
	static struct gpio_callback full_callback;
	bool ready;

	ready = device_is_ready(stepper) &&
		stepper_ctrl_set_event_cb(stepper, on_stepper, NULL) == 0;
	ready = ready && init_switch(&empty_switch, &empty_callback) &&
		init_switch(&full_switch, &full_callback);

	k_thread_create(&publisher_thread, publisher_stack, K_THREAD_STACK_SIZEOF(publisher_stack),
			publish, NULL, NULL, NULL, CONFIG_BRIDLE_ASSAY_PUMP_PUBLISHER_PRIORITY, 0,
			K_NO_WAIT);
	k_thread_name_set(&publisher_thread, "pump_pub");

	if (!ready) {
		LOG_ERR("a device is not ready, pump off");
		state.fault = PUMP_FAULT_DEVICE;
		k_sem_give(&change);
		pump_observe(&state);
		return -ENODEV;
	}

	pump_observe(&state);
	k_thread_create(&control_thread, control_stack, K_THREAD_STACK_SIZEOF(control_stack),
			control, NULL, NULL, NULL, CONFIG_BRIDLE_ASSAY_PUMP_THREAD_PRIORITY, 0,
			K_NO_WAIT);
	k_thread_name_set(&control_thread, "pump");

	return 0;
}
SYS_INIT(pump_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
