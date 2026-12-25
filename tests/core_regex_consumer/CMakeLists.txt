# SPDX-License-Identifier: Apache-2.0
cmake_minimum_required(VERSION 3.25)
project(cx_regex_contracts LANGUAGES CXX)
enable_testing()
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/CXCoreApps.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/CXCoreRegex.cmake")
foreach(test IN ITEMS core_regex core_regex_named core_regex_named_replace core_regex_named_trace compiled_pattern regex_stream_matches core_regex_set core_regex_record_trace
  replacement_template regex_replacement_template regex_replace_callback core_regex_template_callback_trace
  core_linear_regex core_linear_regex_counted linear_regex_ops regex_tokenizer regex_line_stream core_regex_linear_pipeline_trace)
  add_executable(${test} "../${test}.cpp")
  target_link_libraries(${test} PRIVATE CX::CoreRegex)
  add_test(NAME ${test} COMMAND ${test})
endforeach()
