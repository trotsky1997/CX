# SPDX-License-Identifier: Apache-2.0
include_guard(GLOBAL)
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
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_LIST_DIR}/../support>" "$<INSTALL_INTERFACE:include>")

set_target_properties(cxcore PROPERTIES EXPORT_NAME Core)
install(TARGETS cxcore EXPORT CXCoreBaseTargets ARCHIVE DESTINATION lib COMPONENT CXCoreBase OPTIONAL)
install(EXPORT CXCoreBaseTargets NAMESPACE CX:: DESTINATION lib/cmake/CXCoreBase COMPONENT CXCoreBase)
install(FILES "${CMAKE_CURRENT_LIST_DIR}/CXCoreBaseConfig.cmake" DESTINATION lib/cmake/CXCoreBase COMPONENT CXCoreBase)
install(FILES "${CMAKE_CURRENT_LIST_DIR}/../support/cx/core.hpp" "${CMAKE_CURRENT_LIST_DIR}/../support/cx/safety.hpp" DESTINATION include/cx COMPONENT CXCoreBase)
install(DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/../support/cx/core/" DESTINATION include/cx/core COMPONENT CXCoreBase FILES_MATCHING PATTERN "*.hpp" PATTERN "*.inc")
install(FILES "${CMAKE_CURRENT_LIST_DIR}/../support/cx/core.cppm" DESTINATION share/cx/modules COMPONENT CXCoreBase)
