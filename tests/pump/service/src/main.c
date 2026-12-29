/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdlib.h>

#include <zephyr/drivers/counter.h>
#include <zephyr/drivers/gpio/gpio_emul.h>
#include <zephyr/irq_offload.h>
#include <zephyr/kernel.h>
#include <zephyr/ztest.h>

#include <bridle_assay/pump.h>
#include <bridle_assay/syringe.h>

#define PUMP         DT_INST(0, tiac_assay_pump)
#define CAPACITY     DT_PROP(PUMP, syringe_microliter)
#define STEPS_PER_ML DT_PROP(PUMP, microsteps_per_milliliter)
#define DISTANCE     DT_PROP(PUMP, switch_distance_microliter)
#define MAX_RATE     DT_PROP(PUMP, max_flow_rate_microliter_per_second)

/* The default priority of the shell with the pump. */
#define SHELL_PRIORITY 13

#define STEPS(ul) ((int32_t)DIV_ROUND_CLOSEST((int64_t)(ul) * STEPS_PER_ML, 1000))

static struct pump_state last_message;
static int messages;
static K_SEM_DEFINE(unblock, 0, 1);

static enum {
	LISTEN,
	BLOCK,
	SPIN,
	STOP_PUMP,
} listener_action;

static void on_state(const struct zbus_channel *chan)
{
	const struct pump_state *message = zbus_chan_const_msg(chan);

	last_message = *message;
	messages++;

	if (listener_action == BLOCK) {
		(void)k_sem_take(&unblock, K_FOREVER);
	} else if (listener_action == SPIN) {
		while (listener_action == SPIN) {
			k_busy_wait(100);
		}
	} else if (listener_action == STOP_PUMP && message->activity == PUMP_MOVING) {
		listener_action = LISTEN;
		pump_stop();
	}
}

ZBUS_LISTENER_DEFINE(test_listener, on_state);
ZBUS_CHAN_ADD_OBS(pump_chan, test_listener, 0);

static struct pump_state get(void)
{
	struct pump_state s;

	pump_get(&s);

	return s;
}

/* Wait for the end of the command, and give the time that it took. */
static int64_t wait_idle(void)
{
	int64_t start = k_uptime_get();

	while (get().activity != PUMP_IDLE) {
		zassert_true(k_uptime_get() - start < 60000, "the command does not end");
		k_msleep(10);
	}

	return k_uptime_get() - start;
}

static void home(void)
{
	zassert_ok(pump_home(NULL));
	wait_idle();
	/*
	 * The tests move the plunger by hand. The pump then looks for the switch
	 * where it is not, fails, and the second try searches the whole way.
	 */
	if (get().fault == PUMP_FAULT_HOMING) {
		zassert_ok(pump_home(NULL));
		wait_idle();
	}
	zassert_equal(get().fault, PUMP_FAULT_NONE, "fault %d", get().fault);
	zassert_true(get().homed);
}

static void move(int32_t volume_ul)
{
	zassert_ok(pump_move(volume_ul, MAX_RATE, NULL));
	wait_idle();
	zassert_equal(get().fault, PUMP_FAULT_NONE, "fault %d", get().fault);
	zassert_true(get().finished);
}

/* The motor stands: the emulated plunger does not move any more. */
static void assert_stands(void)
{
	int32_t steps = syringe_get_steps();

	k_msleep(500);
	zassert_equal(syringe_get_steps(), steps, "the motor runs");
}

static void before(void *fixture)
{
	ARG_UNUSED(fixture);

	listener_action = LISTEN;
	k_sem_give(&unblock);
	pump_stop();
	syringe_reset_switches();
	syringe_set_volume(3000);
	k_msleep(20);
	k_sem_reset(&unblock);
}

static void after(void *fixture)
{
	ARG_UNUSED(fixture);

	zassert_false(syringe_overrun(), "the plunger hit a mechanical end");
}

ZTEST_SUITE(pump, NULL, NULL, before, after, NULL);

/* Runs first, by its name: the pump was never homed. */
ZTEST(pump, test_0_position_is_unknown_at_start)
{
	zassert_false(get().homed);
	zassert_equal(get().fault, PUMP_FAULT_NONE);
	zassert_equal(pump_move(100, MAX_RATE, NULL), -EPERM);
	assert_stands();
}

ZTEST(pump, test_homing_empties_the_syringe)
{
	static const int32_t starts[] = {3000, CAPACITY, 0, -DISTANCE, -2 * DISTANCE};

	ARRAY_FOR_EACH(starts, i) {
		syringe_set_volume(starts[i]);
		home();
		zassert_true(get().finished);
		zassert_equal(get().volume_ul, 0);
		zassert_equal(syringe_get_steps(), 0, "start %d: at %d", starts[i],
			      syringe_get_steps());
	}
}

ZTEST(pump, test_moves_5_ml_and_back)
{
	home();

	move(5000);
	zassert_equal(syringe_get_steps(), STEPS(5000), "at %d", syringe_get_steps());
	zassert_equal(get().volume_ul, 5000);
	zassert_equal(get().moved_ul, 5000);

	move(-5000);
	zassert_equal(syringe_get_steps(), 0);
	zassert_equal(get().volume_ul, 0);
	zassert_equal(get().moved_ul, -5000);
}

ZTEST(pump, test_move_takes_the_time_of_the_flow_rate)
{
	static const struct {
		int32_t volume_ul;
		uint32_t rate;
	} moves[] = {{5000, MAX_RATE}, {1000, 500}, {-200, 100}};

	home();
	move(1000);

	ARRAY_FOR_EACH(moves, i) {
		int64_t expected = abs(moves[i].volume_ul) * INT64_C(1000) / moves[i].rate;
		int64_t ms;

		zassert_ok(pump_move(moves[i].volume_ul, moves[i].rate, NULL));
		ms = wait_idle();
		zassert_within(ms, expected, expected / 50 + 20, "%lld ms, expected %lld", ms,
			       expected);
	}
}

ZTEST(pump, test_state_changes_before_return)
{
	uint32_t number;

	home();
	number = get().command;

	zassert_ok(pump_move(1000, MAX_RATE, NULL));
	zassert_equal(get().activity, PUMP_MOVING);
	zassert_false(get().finished);
	zassert_equal(get().command, number + 1);
	zassert_equal(pump_move(1, MAX_RATE, NULL), -EBUSY);
	zassert_equal(pump_home(NULL), -EBUSY);
	wait_idle();
	zassert_equal(get().command, number + 1);

	/* Nothing to move: the command ends at once. */
	zassert_ok(pump_move(0, MAX_RATE, NULL));
	zassert_equal(get().activity, PUMP_IDLE);
	zassert_true(get().finished);
	zassert_equal(get().command, number + 2);
}

ZTEST(pump, test_rejects_what_does_not_fit)
{
	home();
	move(100);

	zassert_equal(pump_move(CAPACITY - 99, MAX_RATE, NULL), -ERANGE);
	zassert_equal(pump_move(-101, MAX_RATE, NULL), -ERANGE);
	zassert_equal(pump_move(INT32_MAX, MAX_RATE, NULL), -ERANGE);
	zassert_equal(pump_move(INT32_MIN, MAX_RATE, NULL), -ERANGE);
	zassert_equal(pump_move(100, 0, NULL), -EINVAL);
	zassert_equal(pump_move(100, MAX_RATE + 1, NULL), -EINVAL);
	assert_stands();
	zassert_equal(get().volume_ul, 100);
	zassert_equal(pump_capacity(), CAPACITY);
	zassert_equal(pump_max_rate(), MAX_RATE);

	move(CAPACITY - 100);
	zassert_equal(syringe_get_steps(), STEPS(CAPACITY));
}

ZTEST(pump, test_small_moves_do_not_add_up_errors)
{
	home();

	for (int i = 1; i <= 100; i++) {
		move(7);
		zassert_equal(get().volume_ul, 7 * i);
		zassert_equal(syringe_get_steps(), STEPS(7 * i), "move %d: at %d", i,
			      syringe_get_steps());
	}
	for (int i = 0; i < 100; i++) {
		move(1);
		move(-8);
	}
	zassert_equal(get().volume_ul, 0);
	zassert_equal(syringe_get_steps(), 0);
}

ZTEST(pump, test_stop_keeps_the_moved_volume)
{
	struct pump_state s;

	home();
	move(1000);

	zassert_ok(pump_move(5000, 1000, NULL));
	k_msleep(1234);

	/* No other thread runs: the command stops the motor itself. */
	k_sched_lock();
	pump_stop();
	s = get();
	k_sched_unlock();

	assert_stands();
	zassert_equal(s.activity, PUMP_IDLE);
	zassert_false(s.finished);
	zassert_true(s.homed);
	zassert_within(s.volume_ul, syringe_get_volume(), 1000 / STEPS_PER_ML + 1);
	zassert_within(s.volume_ul, 2234, 40, "volume %d", s.volume_ul);
	zassert_equal(s.moved_ul, s.volume_ul - 1000);

	/* The next move starts from there. */
	move(4000 - s.volume_ul);
	zassert_equal(syringe_get_steps(), STEPS(4000));
}

ZTEST(pump, test_stop_at_any_moment)
{
	home();
	move(1000);

	/* Also between the two edges of a step. */
	for (int i = 0; i < 40; i++) {
		zassert_ok(pump_move(i % 2 == 0 ? 500 : -500, MAX_RATE, NULL));
		k_busy_wait(100 + i * 173);
		pump_stop();
		zassert_within(get().volume_ul, syringe_get_volume(), 1000 / STEPS_PER_ML + 1,
			       "stop %d", i);
	}
	move(1000 - get().volume_ul);
	zassert_equal(syringe_get_steps(), STEPS(1000), "at %d", syringe_get_steps());
}

ZTEST(pump, test_stopped_homing_leaves_the_pump_not_homed)
{
	home();
	move(5000);
	zassert_ok(pump_home(NULL));
	k_msleep(500);
	pump_stop();
	assert_stands();
	zassert_false(get().homed);
	zassert_false(get().finished);
	zassert_equal(get().fault, PUMP_FAULT_NONE);
	zassert_equal(pump_move(100, MAX_RATE, NULL), -EPERM);
}

ZTEST(pump, test_end_switch_too_early)
{
	home();
	syringe_set_switches(-DISTANCE, 4000);

	zassert_ok(pump_move(5000, MAX_RATE, NULL));
	wait_idle();
	zassert_equal(get().fault, PUMP_FAULT_END_SWITCH);
	zassert_false(get().homed);
	zassert_false(get().finished);
	/* The switch stopped the motor at once. */
	zassert_equal(syringe_get_steps(), STEPS(4000), "at %d", syringe_get_steps());
	zassert_within(get().volume_ul, 4000, 1000 / STEPS_PER_ML + 1);
	zassert_equal(pump_move(-100, MAX_RATE, NULL), -EIO);
	assert_stands();

	/* Homing clears the fault. */
	syringe_reset_switches();
	home();
}

ZTEST(pump, test_end_switch_closed_before_the_move)
{
	home();
	move(1000);
	syringe_set_switches(-DISTANCE, 500);

	zassert_equal(pump_move(100, MAX_RATE, NULL), -EIO);
	zassert_equal(get().fault, PUMP_FAULT_END_SWITCH);
	zassert_equal(syringe_get_steps(), STEPS(1000));
}

ZTEST(pump, test_empty_switch_too_early)
{
	home();
	move(3000);
	syringe_set_switches(1000, CAPACITY + DISTANCE);

	zassert_ok(pump_move(-3000, MAX_RATE, NULL));
	wait_idle();
	zassert_equal(get().fault, PUMP_FAULT_END_SWITCH);
	zassert_equal(syringe_get_steps(), STEPS(1000), "at %d", syringe_get_steps());
}

/* A fault makes the position unknown to the pump. */
static void lose_position(void)
{
	home();
	syringe_set_switches(-DISTANCE, 500);
	zassert_ok(pump_move(1000, MAX_RATE, NULL));
	wait_idle();
	zassert_equal(get().fault, PUMP_FAULT_END_SWITCH);
	syringe_reset_switches();
}

ZTEST(pump, test_homing_without_a_switch_and_without_a_position)
{
	int32_t travel = STEPS(CAPACITY) + 2 * STEPS(DISTANCE) + STEPS(DISTANCE) / 4 + 1;

	lose_position();
	/* The switch never closes. The pump gives up after one stroke. */
	syringe_set_switches(INT32_MIN, INT32_MAX);
	syringe_set_volume(CAPACITY);
	zassert_ok(pump_home(NULL));
	wait_idle();
	zassert_equal(get().fault, PUMP_FAULT_HOMING);
	zassert_false(get().homed);
	zassert_equal(syringe_get_steps(), STEPS(CAPACITY) - travel);
	assert_stands();
	/* The test moved the plunger past the end, for lack of a switch. */
	syringe_set_volume(0);
}

ZTEST(pump, test_homing_without_a_switch_but_with_a_position)
{
	home();
	move(4000);
	syringe_set_switches(INT32_MIN, INT32_MAX);
	zassert_ok(pump_home(NULL));
	wait_idle();
	zassert_equal(get().fault, PUMP_FAULT_HOMING);
	/* Half a switch distance beyond the switch, not into the end. */
	zassert_equal(syringe_get_steps(), -STEPS(DISTANCE) - STEPS(DISTANCE) / 2, "at %d",
		      syringe_get_steps());
}

ZTEST(pump, test_homing_from_the_full_switch)
{
	lose_position();
	syringe_set_volume(CAPACITY + DISTANCE);
	zassert_ok(pump_home(NULL));
	wait_idle();
	zassert_equal(get().fault, PUMP_FAULT_NONE);
	zassert_equal(syringe_get_steps(), 0);
}

static bool bounced;

/* One bounce, soon after the empty switch opened. */
static void bounce(struct k_timer *timer)
{
	static const struct gpio_dt_spec empty = GPIO_DT_SPEC_GET(PUMP, empty_gpios);

	if (!bounced && get().activity == PUMP_HOMING && gpio_pin_get_dt(&empty) == 0) {
		bounced = true;
		(void)gpio_emul_input_set(empty.port, empty.pin, 1);
		(void)gpio_emul_input_set(empty.port, empty.pin, 0);
	}
}

static K_TIMER_DEFINE(bounce_timer, bounce, NULL);

ZTEST(pump, test_homing_with_a_switch_that_bounces)
{
	/* The plunger is beyond the empty switch, so homing backs off first. */
	lose_position();
	syringe_set_volume(-DISTANCE - DISTANCE / 2);
	bounced = false;
	zassert_ok(pump_home(NULL));
	k_timer_start(&bounce_timer, K_MSEC(10), K_MSEC(10));
	wait_idle();
	k_timer_stop(&bounce_timer);

	zassert_true(bounced);
	zassert_equal(get().fault, PUMP_FAULT_NONE, "fault %d", get().fault);
	zassert_equal(syringe_get_steps(), 0);
}

ZTEST(pump, test_homing_with_a_switch_that_stays_closed)
{
	syringe_set_switches(INT32_MAX, INT32_MAX);
	zassert_ok(pump_home(NULL));
	wait_idle();
	zassert_equal(get().fault, PUMP_FAULT_HOMING);
	zassert_false(get().homed);
}

ZTEST(pump, test_channel)
{
	home();
	move(500);
	k_msleep(200);

	zassert_equal(last_message.activity, PUMP_IDLE);
	zassert_true(last_message.finished);
	zassert_equal(last_message.volume_ul, 500);
	zassert_equal(last_message.command, get().command);
}

ZTEST(pump, test_listener_that_blocks)
{
	int count;

	home();
	listener_action = BLOCK;
	zassert_ok(pump_move(1000, MAX_RATE, NULL));
	k_msleep(100);
	count = messages;

	wait_idle();
	zassert_equal(syringe_get_steps(), STEPS(1000));
	zassert_equal(messages, count, "the listener did not block");
	move(500);
	pump_stop();

	listener_action = LISTEN;
	k_sem_give(&unblock);
	k_msleep(200);
	zassert_equal(last_message.volume_ul, 1500, "the last state is lost");
}

ZTEST(pump, test_listener_may_call_the_pump)
{
	home();
	listener_action = STOP_PUMP;
	zassert_ok(pump_move(5000, 1000, NULL));
	wait_idle();
	zassert_false(get().finished);
	zassert_true(get().volume_ul < 5000);
	assert_stands();
}

ZTEST(pump, test_motor_that_stops_stepping)
{
	const struct device *counter =
		DEVICE_DT_GET(DT_PHANDLE(DT_PHANDLE(PUMP, stepper), counter));
	int64_t ms;
	uint32_t number;

	home();
	zassert_ok(pump_move(2000, 1000, &number));
	k_msleep(100);
	zassert_ok(counter_stop(counter));

	ms = 100 + wait_idle();
	zassert_equal(get().fault, PUMP_FAULT_MOTOR);
	zassert_false(get().homed);
	zassert_equal(pump_command_result(number), PUMP_FAILED);
	/* Planned: 2 s. The limit: 2 s, a tenth more, and half a second. */
	zassert_within(ms, 2700, 200, "%lld ms", ms);
	zassert_within(get().volume_ul, syringe_get_volume(), 1000 / STEPS_PER_ML + 1);

	home();
}

static void stop_from_isr(const void *delay_us)
{
	k_busy_wait((uintptr_t)delay_us);
	pump_stop();
}

/*
 * A step interrupt can be pending while the caller of pump_stop() has interrupts
 * locked, or is an interrupt itself.
 */
ZTEST(pump, test_stop_from_an_interrupt)
{
	home();
	move(5000);

	for (int i = 0; i < 200; i++) {
		uintptr_t delay_us = i * 37 % 2000;

		zassert_ok(pump_move(i % 2 == 0 ? 600 : -600, MAX_RATE, NULL));
		k_busy_wait(100 + i * 173 % 3000);
		if (i % 4 < 2) {
			irq_offload(stop_from_isr, (const void *)delay_us);
		} else {
			unsigned int key = irq_lock();

			stop_from_isr((const void *)delay_us);
			irq_unlock(key);
		}
		zassert_equal(get().activity, PUMP_IDLE);
		k_msleep(20);
		zassert_equal(get().volume_ul, syringe_get_volume(), "stop %d: %d, syringe %d", i,
			      get().volume_ul, syringe_get_volume());
		zassert_equal(last_message.volume_ul, get().volume_ul);
	}
	move(-get().volume_ul);
	zassert_equal(syringe_get_steps(), 0);
}

ZTEST(pump, test_command_numbers_and_results)
{
	uint32_t first;
	uint32_t second;
	uint32_t third;

	home();
	zassert_ok(pump_move(1000, MAX_RATE, &first));
	zassert_equal(first, get().command);
	zassert_equal(pump_command_result(first), PUMP_RUNNING);
	zassert_equal(pump_command_result(first + 1), PUMP_UNKNOWN);
	zassert_equal(pump_command_result(0), PUMP_UNKNOWN);

	/* Another user stops the move and starts one. */
	pump_stop();
	zassert_ok(pump_move(100, MAX_RATE, &second));
	zassert_equal(second, first + 1);
	zassert_equal(pump_command_result(first), PUMP_STOPPED);
	zassert_equal(pump_command_result(second), PUMP_RUNNING);
	wait_idle();
	zassert_equal(pump_command_result(second), PUMP_FINISHED);

	/*
	 * The next command starts before the publisher runs. The message still
	 * has the end of the one before.
	 */
	zassert_ok(pump_move(0, MAX_RATE, &third));
	zassert_ok(pump_move(500, MAX_RATE, NULL));
	k_msleep(20);
	zassert_equal(last_message.command, third + 1);
	zassert_equal(last_message.ended, third);
	zassert_equal(last_message.result, PUMP_FINISHED);
	wait_idle();
	zassert_equal(pump_command_result(first), PUMP_STOPPED);

	for (int i = 0; i < 8; i++) {
		zassert_ok(pump_move(0, MAX_RATE, NULL));
	}
	zassert_equal(pump_command_result(first), PUMP_UNKNOWN);
}

static int other_runs;

static void like_the_shell(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	while (true) {
		k_msleep(10);
		other_runs++;
	}
}

static K_THREAD_STACK_DEFINE(other_stack, 1024);
static struct k_thread other_thread;

ZTEST(pump, test_listener_that_spins)
{
	k_tid_t other =
		k_thread_create(&other_thread, other_stack, K_THREAD_STACK_SIZEOF(other_stack),
				like_the_shell, NULL, NULL, NULL, SHELL_PRIORITY, 0, K_NO_WAIT);
	int runs;

	listener_action = SPIN;
	zassert_ok(pump_home(NULL));
	k_msleep(100);
	other_runs = 0;
	k_msleep(1000);
	runs = other_runs;

	listener_action = LISTEN;
	k_thread_abort(other);
	zassert_true(runs > 10, "the thread ran %d times", runs);
}

static void caller(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	(void)pump_move(2000, 1000, NULL);
	k_sleep(K_FOREVER);
}

ZTEST(pump, test_aborted_caller)
{
	k_tid_t thread;

	home();
	thread = k_thread_create(&other_thread, other_stack, K_THREAD_STACK_SIZEOF(other_stack),
				 caller, NULL, NULL, NULL, K_PRIO_PREEMPT(1), 0, K_NO_WAIT);
	k_msleep(100);
	k_thread_abort(thread);

	wait_idle();
	zassert_equal(syringe_get_steps(), STEPS(2000));
	assert_stands();
}
