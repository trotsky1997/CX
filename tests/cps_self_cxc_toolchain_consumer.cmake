# SPDX-License-Identifier: Apache-2.0
execute_process(COMMAND "${INSTALLER}" "${CXC_ROOT}" "${INSTALL_PREFIX}"
  --tool cxc "${CXC_NATIVE}" --tool cxc-interpreter "${INTERPRETER}"
  --tool cxc-repl "${REPL}" --tool cxc-cpp2 "${CPPFRONT}"
  --tool cxc-gpu-stage "${STAGE_TOOL}" --replace
  RESULT_VARIABLE installed OUTPUT_VARIABLE usage ERROR_VARIABLE error)
if(NOT installed EQUAL 0)
  message(FATAL_ERROR "CXC toolkit installation failed: ${error}")
endif()
string(JSON cxc GET "${usage}" tools cxc)
string(JSON cppfront GET "${usage}" tools cxc-cpp2)
string(JSON stage GET "${usage}" tools cxc-gpu-stage)

function(cxc_consumer name script)
  execute_process(COMMAND "${PYTHON}" "${CXC_ROOT}/dev/tests/${script}"
    ${ARGN} --directory "${INSTALL_PREFIX}-examples/${name}"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "Installed CXC ${name} failed: ${output} ${error}")
  endif()
endfunction()
cxc_consumer(elf native_codegen_driver_cli.py --compiler "${cxc}")
cxc_consumer(interpreter interpreter_driver_cli.py --compiler "${cxc}")
cxc_consumer(cpp2 cpp2_native_frontend_cli.py --compiler "${cxc}" --cppfront "${cppfront}"
  --include "${INSTALL_PREFIX}/include/cxc/cpp2" --runtime-include "${INSTALL_PREFIX}/include")
if(WIN32 AND DEFINED HOST_CXX)
  cxc_consumer(coff native_source_coff_stage_cli.py --cxc "${cxc}" --stage "${stage}" --linker "${HOST_CXX}")
endif()
message(STATUS "Installed native CXC, Cpp2, interpreter, REPL and stage operated through CPS.")
