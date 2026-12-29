/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/* Only the interface, so that the tests compile. */

#include <zephyr/sys/util.h>

#include <bridle_assay/signals.h>

void signals_set_fluid(uint8_t percent)
{
	ARG_UNUSED(percent);
}

uint8_t signals_get_fluid(void)
{
	return 0;
}

void signals_set_noise(uint16_t amplitude_mv, uint32_t seed)
{
	ARG_UNUSED(amplitude_mv);
	ARG_UNUSED(seed);
}

void signals_fail_adc(bool fail)
{
	ARG_UNUSED(fail);
}

void signals_reset(void)
{
}
