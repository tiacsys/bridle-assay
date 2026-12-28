# SPDX-FileCopyrightText: 2026 TiaC Systems
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)
project(bridle-assay-doc LANGUAGES)

find_package(
  Zephyr REQUIRED COMPONENTS doc
  HINTS $ENV{ZEPHYR_BASE} ${CMAKE_CURRENT_LIST_DIR}/../../zephyr
)

if(NOT DEFINED ZEPHYR_ZDOCS_MODULE_DIR)
  message(FATAL_ERROR "The zdocs module is missing. Run: west update zdocs")
endif()

get_filename_component(ZDOCS_PROJECT_BASE ${CMAKE_CURRENT_LIST_DIR}/.. ABSOLUTE)

execute_process(
  COMMAND west topdir
  OUTPUT_VARIABLE ZDOCS_WEST_TOPDIR
  OUTPUT_STRIP_TRAILING_WHITESPACE
  COMMAND_ERROR_IS_FATAL ANY
)

# A warning stops the build. Thus, a wrong link to Bridle or Zephyr does too.
# Sphinx reads all files each time (-E). If not, it does not repeat a warning.
set(ZDOCS_SPHINXOPTS_EXTRA "-W -E" CACHE STRING "Extra Sphinx options")

# The C API reference shows includes as the code writes them.
set(ZDOCS_DOXYGEN_INC_ROOTS ${ZDOCS_PROJECT_BASE}/include)

list(APPEND CMAKE_MODULE_PATH ${ZEPHYR_ZDOCS_MODULE_DIR}/cmake)
include(zdocs)

set(DOC_REGISTRY ${CMAKE_CURRENT_LIST_DIR}/documents.yaml)

add_docs_from_registry(REGISTRY ${DOC_REGISTRY})
add_doc_check(REGISTRY ${DOC_REGISTRY})
