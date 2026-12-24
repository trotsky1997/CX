# SPDX-License-Identifier: Apache-2.0
cmake_minimum_required(VERSION 4.3)
project(Hello LANGUAGES CXX)

add_library(Hello INTERFACE)
add_library(Hello::Hello ALIAS Hello)
target_include_directories(Hello INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>)
target_compile_features(Hello INTERFACE cxx_std_20)

install(TARGETS Hello
  EXPORT HelloTargets
  INCLUDES DESTINATION include)
install(FILES include/demo.hpp DESTINATION include)
install(PACKAGE_INFO Hello
  EXPORT HelloTargets
  DESTINATION lib/cps
  DEFAULT_TARGETS Hello)
