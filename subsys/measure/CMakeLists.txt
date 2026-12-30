# SPDX-FileCopyrightText: 2026 TiaC Systems
# SPDX-License-Identifier: Apache-2.0

zephyr_library()
zephyr_library_sources(measure.c)
zephyr_library_sources_ifdef(CONFIG_BRIDLE_ASSAY_MEASURE_SHELL measure_shell.c)
zephyr_library_sources_ifdef(CONFIG_BRIDLE_ASSAY_MEASURE_LUA measure_lua.c)
zephyr_library_sources_ifdef(CONFIG_BRIDLE_ASSAY_MEASURE_TELEMETRY measure_telemetry.c)
