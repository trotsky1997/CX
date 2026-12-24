# SPDX-License-Identifier: Apache-2.0
# Exercise the installed analyzer using facts produced by the stage tool.
cmake_minimum_required(VERSION 3.19)

foreach(parameter IN ITEMS INSTALLER SOURCE_ROOT CORE_ARCHIVE LOGGING_ARCHIVE
    ANALYZER_ARCHIVE STAGE_TOOL COMPILER INSTALL_PREFIX CONSUMER)
  if(NOT DEFINED ${parameter} OR "${${parameter}}" STREQUAL "")
    message(FATAL_ERROR "Missing required parameter ${parameter}")
  endif()
endforeach()

if(NOT DEFINED FIXTURE_DIR OR "${FIXTURE_DIR}" STREQUAL "")
  get_filename_component(prefix_absolute "${INSTALL_PREFIX}" ABSOLUTE)
  get_filename_component(prefix_parent "${prefix_absolute}" DIRECTORY)
  get_filename_component(prefix_name "${prefix_absolute}" NAME)
  set(FIXTURE_DIR "${prefix_parent}/${prefix_name}-analyzer-fixture")
endif()
get_filename_component(FIXTURE_DIR "${FIXTURE_DIR}" ABSOLUTE)
file(MAKE_DIRECTORY "${FIXTURE_DIR}")
set(fixture "${FIXTURE_DIR}/analyzer.lowir")
set(report "${FIXTURE_DIR}/lowir-facts.json")

file(WRITE "${fixture}" [=[function @answer() -> i32 {
  block ^entry:
    return i32 42
}
]=])

execute_process(
  COMMAND "${STAGE_TOOL}" lowir-facts --device cpu "${fixture}"
  OUTPUT_FILE "${report}"
  RESULT_VARIABLE stage_result
  ERROR_VARIABLE stage_error)
if(NOT "${stage_result}" STREQUAL "0")
  message(FATAL_ERROR "LowIR facts generation failed (${stage_result}): ${stage_error}")
endif()

execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DINSTALLER=${INSTALLER}"
    "-DSOURCE_ROOT=${SOURCE_ROOT}"
    "-DCORE_ARCHIVE=${CORE_ARCHIVE}"
    "-DLOGGING_ARCHIVE=${LOGGING_ARCHIVE}"
    "-DINSTALL_PREFIX=${INSTALL_PREFIX}"
    "-DPACKAGE_ARGS=--analyzer;${ANALYZER_ARCHIVE}"
    "-DCOMPILER=${COMPILER}"
    "-DCONSUMER=${CONSUMER}"
    "-DEXAMPLE_SOURCE=${SOURCE_ROOT}/examples/cps-self-use/analyzer-installed.cpp"
    "-DEXAMPLE_ARGS=${report}"
    -P "${SOURCE_ROOT}/tests/cps_self_installed_consumer.cmake"
  RESULT_VARIABLE consumer_result
  OUTPUT_VARIABLE consumer_output
  ERROR_VARIABLE consumer_error)
if(NOT "${consumer_result}" STREQUAL "0")
  message(FATAL_ERROR "Installed analyzer consumer failed (${consumer_result}): ${consumer_output}\n${consumer_error}")
endif()
message(STATUS "${consumer_output}")
