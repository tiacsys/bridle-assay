# SPDX-FileCopyrightText: 2026 TiaC Systems
# SPDX-License-Identifier: Apache-2.0

add_subdirectory_ifdef(CONFIG_BRIDLE_ASSAY_HEATER heater)
add_subdirectory_ifdef(CONFIG_BRIDLE_ASSAY_MEASURE measure)
add_subdirectory_ifdef(CONFIG_BRIDLE_ASSAY_PUMP pump)
