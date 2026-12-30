# SPDX-FileCopyrightText: 2026 TiaC Systems
# SPDX-License-Identifier: Apache-2.0

if(CONFIG_BRIDLE_ASSAY_HEATER_PLANT)
  zephyr_library()
  zephyr_library_sources(heater_plant.c)
  zephyr_library_sources_ifdef(CONFIG_BRIDLE_ASSAY_HEATER_PLANT_SHELL heater_plant_shell.c)
endif()

if(CONFIG_BRIDLE_ASSAY_SIGNALS)
  zephyr_library_named(bridle_assay_signals)
  zephyr_library_sources(signals.c)
  zephyr_library_sources_ifdef(CONFIG_BRIDLE_ASSAY_SIGNALS_SHELL signals_shell.c)
endif()

if(CONFIG_BRIDLE_ASSAY_SYRINGE)
  zephyr_library_named(bridle_assay_syringe)
  zephyr_library_sources(syringe.c)
  zephyr_library_sources_ifdef(CONFIG_BRIDLE_ASSAY_SYRINGE_SHELL syringe_shell.c)
endif()

if(CONFIG_BRIDLE_ASSAY_TUBE)
  zephyr_library_named(bridle_assay_tube)
  zephyr_library_sources(tube.c)
  zephyr_library_sources_ifdef(CONFIG_BRIDLE_ASSAY_TUBE_SHELL tube_shell.c)
endif()
