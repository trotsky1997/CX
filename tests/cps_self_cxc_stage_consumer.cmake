# SPDX-License-Identifier: Apache-2.0
if(NOT DEFINED INSTALLER OR NOT DEFINED CXC_ROOT OR NOT DEFINED STAGE_TOOL OR
   NOT DEFINED FIXTURE_TOOL OR NOT DEFINED INSTALL_PREFIX)
  message(FATAL_ERROR "INSTALLER, CXC_ROOT, STAGE_TOOL, FIXTURE_TOOL and INSTALL_PREFIX are required")
endif()

execute_process(
  COMMAND "${INSTALLER}" "${CXC_ROOT}" "${INSTALL_PREFIX}"
          --tool cxc-gpu-stage "${STAGE_TOOL}" --replace
  RESULT_VARIABLE installed OUTPUT_VARIABLE usage ERROR_VARIABLE errors)
if(NOT installed STREQUAL "0")
  message(FATAL_ERROR "CXC stage installation failed (${installed}): ${errors}")
endif()
string(JSON stage GET "${usage}" tools cxc-gpu-stage)

set(fixture_dir "${INSTALL_PREFIX}/coff-fixture")
file(MAKE_DIRECTORY "${fixture_dir}")
execute_process(
  COMMAND "${FIXTURE_TOOL}" "${fixture_dir}"
  RESULT_VARIABLE generated OUTPUT_VARIABLE fixture_output ERROR_VARIABLE fixture_error)
if(NOT generated STREQUAL "0")
  message(FATAL_ERROR "COFF fixture generation failed (${generated}): ${fixture_error}")
endif()
set(root "${fixture_dir}/root.obj")
set(library "${fixture_dir}/library.lib")
if(NOT EXISTS "${root}" OR NOT EXISTS "${library}")
  message(FATAL_ERROR "COFF fixture is missing root.obj or library.lib: ${fixture_output}")
endif()

execute_process(
  COMMAND "${stage}" coff-archive-info --device cpu "${library}"
  RESULT_VARIABLE info_status OUTPUT_VARIABLE info ERROR_VARIABLE info_error)
if(NOT info_status STREQUAL "0")
  message(FATAL_ERROR "Installed CXC stage archive inspection failed (${info_status}): ${info_error}")
endif()
string(JSON member_count LENGTH "${info}" members)
if(NOT member_count EQUAL 3)
  message(FATAL_ERROR "Expected three COFF archive members, got ${member_count}: ${info}")
endif()

set(inputs "${fixture_dir}/inputs.txt")
file(WRITE "${inputs}" "root.obj\nlibrary.lib\n")
execute_process(
  COMMAND "${stage}" coff-archive-link --device cpu "${inputs}"
  RESULT_VARIABLE link_status OUTPUT_VARIABLE link ERROR_VARIABLE link_error)
if(NOT link_status STREQUAL "0")
  message(FATAL_ERROR "Installed CXC stage archive link failed (${link_status}): ${link_error}")
endif()
string(JSON extraction_count LENGTH "${link}" extractions)
if(NOT extraction_count EQUAL 2)
  message(FATAL_ERROR "Expected two COFF archive extractions, got ${extraction_count}: ${link}")
endif()
