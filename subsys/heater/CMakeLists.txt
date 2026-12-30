# SPDX-FileCopyrightText: 2026 TiaC Systems
# SPDX-License-Identifier: Apache-2.0

zephyr_library()
zephyr_library_sources(heater.c)
zephyr_library_sources_ifdef(CONFIG_BRIDLE_ASSAY_HEATER_SHELL heater_shell.c)
zephyr_library_sources_ifdef(CONFIG_BRIDLE_ASSAY_HEATER_LUA heater_lua.c)
zephyr_library_sources_ifdef(CONFIG_BRIDLE_ASSAY_HEATER_RPC heater_rpc.c)
zephyr_library_sources_ifdef(CONFIG_BRIDLE_ASSAY_HEATER_TELEMETRY heater_telemetry.c)
