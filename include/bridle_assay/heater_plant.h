/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Control of the emulated heater hardware
 */

#ifndef BRIDLE_ASSAY_HEATER_PLANT_H_
#define BRIDLE_ASSAY_HEATER_PLANT_H_

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @defgroup bridle_assay_heater_plant Heater emulation
 * @brief Change the emulated hardware, for tests and demonstrations
 *
 * The heater does not use these functions. All temperatures are in
 * millidegrees Celsius.
 * @{
 */

/** @brief Temperature of the thermal model. */
int32_t heater_plant_get_temperature(void);

/** @brief True if the heating element gets power, as its output pin tells. */
bool heater_plant_element_is_on(void);

/**
 * @brief Set the temperature of the thermal model
 *
 * @param temperature_mc New temperature. The model continues from there.
 */
void heater_plant_set_temperature(int32_t temperature_mc);

/**
 * @brief Make the sensor fail, or repair it
 *
 * @param fail If true, each measurement fails.
 */
void heater_plant_fail_sensor(bool fail);

/** @} */

#ifdef __cplusplus
}
#endif

#endif /* BRIDLE_ASSAY_HEATER_PLANT_H_ */
