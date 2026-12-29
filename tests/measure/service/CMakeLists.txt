# SPDX-FileCopyrightText: 2026 TiaC Systems
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(bridle_assay_measure_service LANGUAGES C)

target_sources(app PRIVATE src/main.c src/observer.c)

# measure_observer.h is not public.
target_include_directories(app PRIVATE ../../../subsys/measure)
