# SPDX-FileCopyrightText: 2026 TiaC Systems
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(bridle_assay_telemetry LANGUAGES C)

# The decoder from the tests of the telemetry service: it checks the schema too.
set(decoder ${ZEPHYR_BRIDLE_MODULE_DIR}/tests/subsys/telemetry/src/decoder)

target_include_directories(app PRIVATE ${decoder})
target_sources(app PRIVATE
  ${decoder}/telemetry_decode.c
  src/reader.c
)
target_sources_ifdef(CONFIG_BRIDLE_ASSAY_HEATER app PRIVATE src/heater.c)
target_sources_ifdef(CONFIG_BRIDLE_ASSAY_PUMP app PRIVATE src/pump.c)
target_sources_ifdef(CONFIG_BRIDLE_ASSAY_MEASURE app PRIVATE src/measure.c)
