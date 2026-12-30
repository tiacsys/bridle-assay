/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Syringe pump system function
 */

#ifndef BRIDLE_ASSAY_PUMP_H_
#define BRIDLE_ASSAY_PUMP_H_

#include <stdbool.h>
#include <stdint.h>
#include <zephyr/zbus/zbus.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @defgroup bridle_assay_pump Syringe pump
 * @brief The system function "pump"
 *
 * Volumes are in microlitres (5 ml is 5000), flow rates in microlitres per
 * second. The volume of the syringe is 0 when it is empty. The functions do
 * not block.
 *
 * pump_home() and pump_move() start a command, give its number and return. The
 * command ends on its own. To wait for the end, call pump_command_result()
 * with the number until the result is not ::PUMP_RUNNING.
 * @{
 */

/** What the pump does. */
enum pump_activity {
	/** Nothing moves. */
	PUMP_IDLE,
	/** The pump looks for the empty end. */
	PUMP_HOMING,
	/** The pump moves a volume. */
	PUMP_MOVING,
};

/** Why the pump cannot move. */
enum pump_fault {
	/** No fault. */
	PUMP_FAULT_NONE,
	/** An end switch closed where it must not. */
	PUMP_FAULT_END_SWITCH,
	/** Homing did not find the empty switch, or the switch stays closed. */
	PUMP_FAULT_HOMING,
	/** The stepper controller failed, or it stopped before the end. */
	PUMP_FAULT_MOTOR,
	/** A device of the pump was not ready at start. This fault stays. */
	PUMP_FAULT_DEVICE,
};

/** How a command ended. */
enum pump_result {
	/** The command did not end yet. */
	PUMP_RUNNING,
	/** The command ran to its end. */
	PUMP_FINISHED,
	/** pump_stop() ended the command. */
	PUMP_STOPPED,
	/** A fault ended the command. */
	PUMP_FAILED,
	/** No result: the number is not one of the last commands. */
	PUMP_UNKNOWN,
};

/** State of the pump. */
struct pump_state {
	/** The current activity. */
	enum pump_activity activity;
	/** The pump knows the position of the plunger. */
	bool homed;
	/** The last command ran to its end. False after a stop or a fault. */
	bool finished;
	/** Volume in the syringe. Without @c homed, the last known value. */
	int32_t volume_ul;
	/** Volume that the last move added to the syringe. Negative: pushed out. */
	int32_t moved_ul;
	/** Current fault. pump_home() clears it. */
	enum pump_fault fault;
	/** Number of the last accepted command, from 1. */
	uint32_t command;
	/** Number of the last command that ended. */
	uint32_t ended;
	/** How the command @c ended ended. It stays while the next one runs. */
	enum pump_result result;
};

/**
 * @brief Channel with the state of the pump, type struct pump_state
 *
 * A separate thread of low priority publishes the newest state after a
 * change. Thus, a message comes after the change, and states in between can
 * be missing. To read the state, use pump_get().
 *
 * A listener runs on this thread. It may call the pump functions. A listener
 * that blocks delays the later messages, but not the pump.
 */
ZBUS_CHAN_DECLARE(pump_chan);

/** @brief Volume that the syringe holds, from devicetree */
int32_t pump_capacity(void);

/** @brief Highest flow rate that the pump accepts, from devicetree */
uint32_t pump_max_rate(void);

/**
 * @brief Find the empty end, and empty the syringe
 *
 * The pump does not know the position at start. It moves the plunger until the
 * empty switch closes, and then to volume 0. This pushes out what the syringe
 * holds. The command also clears a fault.
 *
 * To find the switch, the pump moves at most the syringe volume and 2.25
 * switch distances. After a good homing, it moves at most to a little beyond
 * the empty switch. After ::PUMP_FAULT_HOMING, check the switch before you home
 * again.
 *
 * @param[out] command Number of this command, or NULL.
 *
 * @retval 0 The command started.
 * @retval -EBUSY A command runs.
 * @retval -ENODEV A device of the pump is not ready.
 */
int pump_home(uint32_t *command);

/**
 * @brief Move a volume at a flow rate
 *
 * The state contains the new command when the function returns. The pump moves
 * at most this volume, also if the caller does nothing more.
 *
 * @param volume_ul Volume to draw into the syringe. A negative volume pushes
 *                  liquid out.
 * @param rate_ul_per_s Flow rate, from 1 to pump_max_rate().
 * @param[out] command Number of this command, or NULL.
 *
 * @retval 0 The command started.
 * @retval -EINVAL The flow rate is out of range.
 * @retval -ERANGE The volume does not fit into the syringe.
 * @retval -EBUSY A command runs.
 * @retval -EPERM The pump is not homed.
 * @retval -EIO The pump has a fault.
 * @retval -ENODEV A device of the pump is not ready.
 */
int pump_move(int32_t volume_ul, uint32_t rate_ul_per_s, uint32_t *command);

/**
 * @brief How a command ended
 *
 * The pump remembers the last 8 commands. Thus, a later command does not hide
 * the result.
 *
 * @param command Number from pump_home() or pump_move().
 */
enum pump_result pump_command_result(uint32_t command);

/**
 * @brief Stop at once
 *
 * The motor stops when the function returns. At most one step can follow, if
 * the caller has interrupts locked. A stopped homing leaves the pump not homed.
 * After a stopped move, the pump knows the volume it moved. The exact value is
 * in the state when the control thread ran. Before that, an interrupt, a caller
 * with interrupts locked or a cooperative thread can read one step less.
 *
 * With an error, the motor can still run. The pump then has the fault
 * PUMP_FAULT_MOTOR, or PUMP_FAULT_DEVICE as before.
 *
 * @retval 0 The motor stands.
 * @retval -ENODEV A device of the pump is not ready.
 * @return Another negative error of the stepper controller.
 */
int pump_stop(void);

/**
 * @brief Stop at once, if this command still runs
 *
 * With this, a caller stops only what it started. The function does not block.
 *
 * @param command Number from pump_home() or pump_move().
 *
 * @retval 0 The motor stands.
 * @retval -ESRCH The command does not run. The function stopped nothing.
 * @return Another negative error, as pump_stop().
 */
int pump_stop_command(uint32_t command);

/**
 * @brief Read the state
 *
 * @param[out] state Copy of the current state.
 */
void pump_get(struct pump_state *state);

/** @} */

#ifdef __cplusplus
}
#endif

#endif /* BRIDLE_ASSAY_PUMP_H_ */
