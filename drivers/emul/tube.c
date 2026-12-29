/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/* Only the interface, so that the tests compile. */

#include <zephyr/sys/util.h>

#include <bridle_assay/tube.h>

void tube_insert(uint32_t volume_ul)
{
	ARG_UNUSED(volume_ul);
}

uint32_t tube_volume(void)
{
	return 0;
}

uint32_t tube_content(void)
{
	return 0;
}
