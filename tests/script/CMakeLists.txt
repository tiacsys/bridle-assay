# SPDX-FileCopyrightText: 2026 TiaC Systems
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(bridle_assay_script LANGUAGES C)

target_sources(app PRIVATE src/heater.c src/measure.c src/pump.c)

# The heater calls the test instead of gpio_pin_set_dt().
get_property(libs GLOBAL PROPERTY ZEPHYR_LIBS)
list(FILTER libs INCLUDE REGEX "subsys__heater$")
if(NOT libs)
  message(FATAL_ERROR "no library of the heater")
endif()
target_compile_options(${libs} PRIVATE -include ${CMAKE_CURRENT_SOURCE_DIR}/src/fault.h)

# The pump calls the test instead of stepper_ctrl_stop().
get_property(libs GLOBAL PROPERTY ZEPHYR_LIBS)
list(FILTER libs INCLUDE REGEX "subsys__pump$")
if(NOT libs)
  message(FATAL_ERROR "no library of the pump")
endif()
target_compile_options(${libs} PRIVATE -include ${CMAKE_CURRENT_SOURCE_DIR}/src/pump_fault.h)
