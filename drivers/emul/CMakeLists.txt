# SPDX-FileCopyrightText: 2026 TiaC Systems
# SPDX-License-Identifier: Apache-2.0

if(CONFIG_BRIDLE_ASSAY_HEATER_PLANT)
  zephyr_library()
  zephyr_library_sources(heater_plant.c)
endif()
