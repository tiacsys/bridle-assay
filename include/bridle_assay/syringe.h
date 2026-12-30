/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Emulated syringe of the syringe pump
 */

#ifndef BRIDLE_ASSAY_SYRINGE_H_
#define BRIDLE_ASSAY_SYRINGE_H_

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @defgroup bridle_assay_syringe Emulated syringe
 * @brief What the emulated hardware really does
 *
 * The syringe counts the step pulses on the GPIOs on its own. Thus, a test can
 * compare its volume with the volume that the pump reports.
 * @{
 */

/** @brief Volume in the syringe, in microlitres */
int32_t syringe_get_volume(void);

/** @brief Position of the plunger, in steps from the empty syringe */
int32_t syringe_get_steps(void);

/** @brief Move the plunger by hand, without the motor */
void syringe_set_volume(int32_t volume_ul);

/**
 * @brief Set where the end switches close
 *
 * @param empty_at_ul The empty switch is closed at this volume and below.
 * @param full_at_ul The full switch is closed at this volume and above.
 */
void syringe_set_switches(int32_t empty_at_ul, int32_t full_at_ul);

/** @brief Set the switches back to the places from devicetree */
void syringe_reset_switches(void);

/**
 * @brief The plunger went past a mechanical end
 *
 * The mechanical ends are one switch distance outside the switches.
 * syringe_set_volume() clears this.
 */
bool syringe_overrun(void);

/**
 * @brief Set the function that gets the liquid
 *
 * The syringe calls it for each motor step that pushes liquid out. Below volume
 * 0 the syringe is empty and pushes nothing. The function can run in an
 * interrupt.
 *
 * @param pushed The function, or NULL.
 */
void syringe_on_push(void (*pushed)(void));

/** @} */

#ifdef __cplusplus
}
#endif

#endif /* BRIDLE_ASSAY_SYRINGE_H_ */
