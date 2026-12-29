/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Emulated tube between the syringe and the fluid detector
 */

#ifndef BRIDLE_ASSAY_TUBE_H_
#define BRIDLE_ASSAY_TUBE_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @defgroup bridle_assay_tube Emulated tube
 * @brief Where the liquid of the syringe goes
 *
 * A valve at the syringe switches by itself: the syringe draws from a reservoir
 * and pushes into the tube. Thus, the content of the tube never gets smaller. If
 * it is larger than the volume of the tube, the liquid reaches the fluid detector.
 * @{
 */

/**
 * @brief Insert a new, empty tube
 *
 * @param volume_ul Volume up to the detector, in microlitres. 0: the volume from
 *                  devicetree, with the variation from Kconfig.
 */
void tube_insert(uint32_t volume_ul);

/** @brief Volume of the tube up to the detector, in microlitres */
uint32_t tube_volume(void);

/** @brief Liquid that the syringe pushed into this tube, in microlitres */
uint32_t tube_content(void);

/** @} */

#ifdef __cplusplus
}
#endif

#endif /* BRIDLE_ASSAY_TUBE_H_ */
