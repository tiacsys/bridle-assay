/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Heater system function
 */

#ifndef BRIDLE_ASSAY_HEATER_H_
#define BRIDLE_ASSAY_HEATER_H_

#include <stdbool.h>
#include <stdint.h>
#include <zephyr/zbus/zbus.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @defgroup bridle_assay_heater Heater
 * @brief The system function "heat"
 *
 * All temperatures are in millidegrees Celsius (37 °C is 37000). The
 * functions do not block.
 *
 * A control thread of the heater switches the element on. A command changes
 * the state and wakes this thread.
 * @{
 */

/** Why the heater cannot heat. */
enum heater_fault {
	/** No fault. */
	HEATER_FAULT_NONE,
	/** The sensor gave no temperature. */
	HEATER_FAULT_SENSOR,
	/** The temperature is above the hard limit. */
	HEATER_FAULT_OVERTEMPERATURE,
	/** A device of the heater was not ready at start. This fault stays. */
	HEATER_FAULT_DEVICE,
};

/** State of the heater. */
struct heater_state {
	/** Last measured temperature. */
	int32_t temperature_mc;
	/** Last accepted target. */
	int32_t target_mc;
	/** The heater holds the target. */
	bool on;
	/** The heater is on and the temperature is in the tolerance of the target. */
	bool reached;
	/** Current fault. A fault switches the heater off. */
	enum heater_fault fault;
	/**
	 * Fault that switched the heater off. It stays after the fault is gone,
	 * until the next heater_set() or heater_off().
	 */
	enum heater_fault trip;
};

/**
 * @brief Channel with the state of the heater, type struct heater_state
 *
 * A separate thread of low priority publishes the newest state after a
 * change. Thus, a message comes after the change, and states in between can
 * be missing. To read the state, use heater_get().
 *
 * A listener runs on this thread. It may call the heater functions. A
 * listener that blocks delays the later messages, but not the heater.
 */
ZBUS_CHAN_DECLARE(heater_chan);

/** @brief Lowest target that the heater accepts, from devicetree. */
int32_t heater_min_target(void);

/**
 * @brief Highest target that the heater accepts
 *
 * This is the hard limit minus the largest rise in one control period.
 */
int32_t heater_max_target(void);

/**
 * @brief Set a target and switch the heater on
 *
 * The state contains the new target when the function returns.
 *
 * @param target_mc Target, from heater_min_target() to heater_max_target().
 *
 * @retval 0 The heater accepted the target.
 * @retval -ERANGE The target is out of range. The state did not change.
 * @retval -EIO The heater has a fault. The state did not change.
 */
int heater_set(int32_t target_mc);

/**
 * @brief heater_set() that gives the number of this setting
 *
 * With the number, a caller can later switch off only what it switched on, see
 * heater_off_setting().
 *
 * @param target_mc As for heater_set().
 * @param[out] setting Number of this setting, from 1, or NULL.
 *
 * @return As heater_set().
 */
int heater_set_numbered(int32_t target_mc, uint32_t *setting);

/**
 * @brief Switch the heater off, if nobody has set it since then
 *
 * The function does not block.
 *
 * @param setting Number from heater_set_numbered().
 *
 * @retval 0 The element has no power.
 * @retval -ESRCH The heater is off, or another setting came after this one.
 *                The function did nothing.
 * @return Another negative error, as heater_off().
 */
int heater_off_setting(uint32_t setting);

/**
 * @brief Switch the heater off
 *
 * The function switches the element off before it returns, also if the control
 * thread waits for the sensor. With an error, the element can still have power.
 *
 * @retval 0 The element has no power.
 * @retval -ENODEV The output of the element is not ready.
 * @return Another negative error of the GPIO driver.
 */
int heater_off(void);

/**
 * @brief Read the state
 *
 * @param[out] state Copy of the current state.
 */
void heater_get(struct heater_state *state);

/** @} */

#ifdef __cplusplus
}
#endif

#endif /* BRIDLE_ASSAY_HEATER_H_ */
