# SPDX-FileCopyrightText: 2026 TiaC Systems
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(bridle_assay_outputs_off LANGUAGES C)

# Two programs, so that each ends within its timeout: the parameters of the
# scripts, and all other tests.
target_sources(app PRIVATE src/helpers.c ../../app/src/outputs_off.c)
if(CONFIG_APP_TEST_PARAMS)
  target_sources(app PRIVATE src/params.c)
else()
  target_sources(app PRIVATE src/full_assay.c src/main.c src/tube.c)
endif()

# The scripts of the application, unchanged
bridle_script(../../app/scripts/assay.lua ../../app/scripts/full_assay.lua)

# The heater and the pump call the test instead of their drivers.
get_property(libs GLOBAL PROPERTY ZEPHYR_LIBS)
list(FILTER libs INCLUDE REGEX "subsys__(heater|pump)$")
list(LENGTH libs count)
if(NOT count EQUAL 2)
  message(FATAL_ERROR "no libraries of the heater and the pump: ${libs}")
endif()
foreach(lib ${libs})
  target_compile_options(${lib} PRIVATE -include ${CMAKE_CURRENT_SOURCE_DIR}/src/fault.h)
endforeach()
