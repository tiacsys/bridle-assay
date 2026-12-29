/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Emulated analog signals
 */

#ifndef BRIDLE_ASSAY_SIGNALS_H_
#define BRIDLE_ASSAY_SIGNALS_H_

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @defgroup bridle_assay_signals Emulated signals
 * @brief What the emulated ADC sees
 *
 * The voltage of the fluid detector follows the fluid in front of it. Each other
 * channel has a slow triangle wave. All channels have noise. The same seed gives
 * the same noise.
 * @{
 */

/**
 * @brief Set how much fluid is at the detector
 *
 * @param percent From 0 (dry) to 100 (full). More counts as 100.
 */
void signals_set_fluid(uint8_t percent);

/** @brief How much fluid is at the detector, in percent */
uint8_t signals_get_fluid(void);

/**
 * @brief Set the noise, and start its sequence again
 *
 * @param amplitude_mv The noise is from minus this value to plus this value.
 * @param seed Start of the sequence. 0 counts as 1.
 */
void signals_set_noise(uint16_t amplitude_mv, uint32_t seed);

/** @brief Make each read of the ADC fail, or repair it */
void signals_fail_adc(bool fail);

/** @brief Go back to the state at start: no fluid, noise from devicetree */
void signals_reset(void);

/** @} */

#ifdef __cplusplus
}
#endif

#endif /* BRIDLE_ASSAY_SIGNALS_H_ */
