# SPDX-License-Identifier: Apache-2.0
# Install the actual owned executables through their native CPS layouts.
execute_process(COMMAND "${INSTALLER}" "${SOURCE_ROOT}" "${INSTALL_PREFIX}"
  --tool cx "${CX}" --tool cxlsp "${LSP}" --tool cxtsp "${TSP}"
  --tool cxdap "${DAP}" --tool cxdbg "${DBG}" --replace
  RESULT_VARIABLE installed OUTPUT_VARIABLE usage ERROR_VARIABLE errors)
if(NOT installed EQUAL 0)
  message(FATAL_ERROR "Native editor tool installation failed: ${errors}")
endif()
foreach(name IN ITEMS cx cxlsp cxtsp cxdap cxdbg)
  string(JSON path_${name} GET "${usage}" tools "${name}")
endforeach()
execute_process(COMMAND "${PYTHON}" "${SOURCE_ROOT}/tests/owned_editor_tools_cli.py"
  --cxlsp "${path_cxlsp}" --cxtsp "${path_cxtsp}"
  --cxdap "${path_cxdap}" --cxdbg "${path_cxdbg}"
  RESULT_VARIABLE editor_status OUTPUT_VARIABLE editor_output ERROR_VARIABLE editor_error)
if(NOT editor_status EQUAL 0)
  message(FATAL_ERROR "Installed editor tools failed: ${editor_output} ${editor_error}")
endif()
execute_process(COMMAND "${path_cx}" cps offline-usage
  --from "${INSTALL_PREFIX}/lib/cps/cxtsp/cxtsp.cps" --name cxtsp
  --configuration Debug --json
  RESULT_VARIABLE cx_status OUTPUT_VARIABLE resolved ERROR_VARIABLE cx_error)
if(NOT cx_status EQUAL 0)
  message(FATAL_ERROR "Installed CX could not resolve its CXTSP tool: ${resolved} ${cx_error}")
endif()
string(JSON resolved_tool GET "${resolved}" usage tools 0)
file(TO_CMAKE_PATH "${resolved_tool}" resolved_tool)
file(TO_CMAKE_PATH "${path_cxtsp}" installed_tool)
if(NOT resolved_tool STREQUAL installed_tool)
  message(FATAL_ERROR "Offline CPS resolution selected a different executable: ${resolved_tool}")
endif()
message(STATUS "Installed CX resolves the installed CXTSP and all owned editor tool sessions completed.")
