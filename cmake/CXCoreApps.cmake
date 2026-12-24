# SPDX-License-Identifier: Apache-2.0
find_package(Threads REQUIRED)

add_library(cxcore STATIC EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/../support/cx/core/error_report.cpp")
target_sources(cxcore PRIVATE
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/core/utf16_stream.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/core/text_line_map.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/core/text_line_selection.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/core/text_newline_normalization.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/core/record_stream.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/core/error_cause_chain.cpp")
add_library(CX::Core ALIAS cxcore)
target_compile_features(cxcore PUBLIC cxx_std_23)
target_include_directories(cxcore PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_LIST_DIR}/../support>")

add_library(cxcore-async STATIC EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/../support/cx/async/work_scope.cpp")
add_library(CX::CoreAsync ALIAS cxcore-async)
target_link_libraries(cxcore-async PUBLIC CX::Core Threads::Threads)

add_library(cxcore-app STATIC EXCLUDE_FROM_ALL
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/app/process_native.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/app/environment_native.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/app/capture_native.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/app/pipe_native.cpp")
add_library(CX::CoreApp ALIAS cxcore-app)
target_link_libraries(cxcore-app PUBLIC CX::Core)
if(WIN32)
  target_compile_definitions(cxcore-app PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

add_library(cx-model INTERFACE)
add_library(CX::Model ALIAS cx-model)
target_compile_features(cx-model INTERFACE cxx_std_23)
target_link_libraries(cx-model INTERFACE CX::ModelNative)
add_library(cxcore-model INTERFACE)
add_library(CX::CoreModel ALIAS cxcore-model)
target_link_libraries(cxcore-model INTERFACE CX::Core CX::Model)
add_library(cxcore-config INTERFACE)
add_library(CX::CoreConfig ALIAS cxcore-config)
target_link_libraries(cxcore-config INTERFACE CX::CoreFS CX::CoreModel)
