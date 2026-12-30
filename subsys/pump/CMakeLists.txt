# SPDX-FileCopyrightText: 2026 TiaC Systems
# SPDX-License-Identifier: Apache-2.0

zephyr_library()
zephyr_library_sources(pump.c)
zephyr_library_sources_ifdef(CONFIG_BRIDLE_ASSAY_PUMP_SHELL pump_shell.c)
zephyr_library_sources_ifdef(CONFIG_BRIDLE_ASSAY_PUMP_LUA pump_lua.c)
zephyr_library_sources_ifdef(CONFIG_BRIDLE_ASSAY_PUMP_RPC pump_rpc.c)
zephyr_library_sources_ifdef(CONFIG_BRIDLE_ASSAY_PUMP_TELEMETRY pump_telemetry.c)
