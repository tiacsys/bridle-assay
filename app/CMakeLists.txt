# SPDX-FileCopyrightText: 2026 TiaC Systems
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(bridle_assay LANGUAGES C)

target_sources(app PRIVATE src/main.c)

# Put the scripts into the firmware. Without CONFIG_SCRIPT, this does nothing.
bridle_script(
  scripts/heat.lua
  scripts/too_hot.lua
)
