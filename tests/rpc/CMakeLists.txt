# SPDX-FileCopyrightText: 2026 TiaC Systems
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(bridle_assay_rpc LANGUAGES C)

# With the rule of the application for scripts, so that the tests see both rules.
target_sources(app PRIVATE src/main.c src/client.c ../../app/src/outputs_off.c)

# The scripts of the application, unchanged: a program starts them with values.
bridle_script(../../app/scripts/assay.lua ../../app/scripts/full_assay.lua)
