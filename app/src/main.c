/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

#include <zephyr/logging/log.h>

#include "script_file.h"

LOG_MODULE_REGISTER(bridle_assay, CONFIG_BRIDLE_ASSAY_LOG_LEVEL);

int main(void)
{
	LOG_INF("Bridle Assay started");

	if (IS_ENABLED(CONFIG_BRIDLE_ASSAY_SCRIPT_FILE)) {
		script_file_start();
	}

	return 0;
}
