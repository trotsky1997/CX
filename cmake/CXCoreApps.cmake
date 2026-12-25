# SPDX-License-Identifier: Apache-2.0
find_package(Threads REQUIRED)

include("${CMAKE_CURRENT_LIST_DIR}/CXCoreBase.cmake")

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
