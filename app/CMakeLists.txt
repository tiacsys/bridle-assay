# SPDX-FileCopyrightText: 2026 TiaC Systems
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(bridle_assay LANGUAGES C)

target_sources(app PRIVATE src/main.c)

if(CONFIG_SCRIPT AND (CONFIG_BRIDLE_ASSAY_HEATER OR CONFIG_BRIDLE_ASSAY_MEASURE OR
   CONFIG_BRIDLE_ASSAY_PUMP))
  target_sources(app PRIVATE src/outputs_off.c)
endif()

if(CONFIG_BRIDLE_ASSAY_SCRIPT_FILE)
  # The bottom part uses the PC: it is built with the runner of native_sim.
  target_sources(app PRIVATE src/script_file.c)
  target_sources(native_simulator INTERFACE src/script_file_bottom.c)
endif()

# Put the scripts into the firmware. Without CONFIG_SCRIPT, this does nothing.
bridle_script(
  scripts/assay.lua
  scripts/dose.lua
  scripts/full_assay.lua
  scripts/heat.lua
  scripts/record.lua
  scripts/too_hot.lua
)
