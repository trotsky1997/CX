# SPDX-License-Identifier: Apache-2.0
add_library(cxcore-regex STATIC EXCLUDE_FROM_ALL
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/regex/regex_impl.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/regex/regex_ops.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/regex/linear_compile.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/regex/linear_execute.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/regex/set.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/regex/linear_ops.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/regex/replace_callback.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/regex/tokenize.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/regex/line_stream.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/regex/replacement_template.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/regex/compiled_pattern.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/regex/named.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/regex/stream_matches.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/regex/capture_projection.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/regex/token_offset_projection.cpp")
add_library(CX::CoreRegex ALIAS cxcore-regex)
target_compile_features(cxcore-regex PUBLIC cxx_std_23)
target_link_libraries(cxcore-regex PUBLIC CX::Core)
