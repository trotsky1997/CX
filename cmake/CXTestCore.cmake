# SPDX-License-Identifier: Apache-2.0
include_guard(GLOBAL)
find_package(Threads REQUIRED)
add_library(cx-test STATIC EXCLUDE_FROM_ALL
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/test/event_listener.cpp" "${CMAKE_CURRENT_LIST_DIR}/../support/cx/test/scoped_fixture.cpp" "${CMAKE_CURRENT_LIST_DIR}/../support/cx/test/junit_report.cpp" "${CMAKE_CURRENT_LIST_DIR}/../support/cx/test/parameterized_named_fixture.cpp" "${CMAKE_CURRENT_LIST_DIR}/../support/cx/test/unit.cpp" "${CMAKE_CURRENT_LIST_DIR}/../support/cx/test/report.cpp" "${CMAKE_CURRENT_LIST_DIR}/../support/cx/test/runner_main.cpp" "${CMAKE_CURRENT_LIST_DIR}/../support/cx/test/capture_streams.cpp" "${CMAKE_CURRENT_LIST_DIR}/../support/cx/test/merge.cpp" "${CMAKE_CURRENT_LIST_DIR}/../support/cx/test/tap_report.cpp" "${CMAKE_CURRENT_LIST_DIR}/../support/cx/test/jsonl_report.cpp")
add_library(CX::Test ALIAS cx-test)
target_compile_features(cx-test PUBLIC cxx_std_23)
target_link_libraries(cx-test PUBLIC CX::Core Threads::Threads)
set_target_properties(cx-test PROPERTIES EXPORT_NAME Test)
target_include_directories(cx-test PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_LIST_DIR}/../support>" "$<INSTALL_INTERFACE:include>")
install(TARGETS cx-test EXPORT CXTestCoreTargets ARCHIVE DESTINATION lib COMPONENT CXTestCore OPTIONAL)
install(EXPORT CXTestCoreTargets NAMESPACE CX:: DESTINATION lib/cmake/CXTestCore COMPONENT CXTestCore)
install(FILES "${CMAKE_CURRENT_LIST_DIR}/CXTestCoreConfig.cmake" DESTINATION lib/cmake/CXTestCore COMPONENT CXTestCore)
install(FILES "${CMAKE_CURRENT_LIST_DIR}/../support/cx/test_unit.hpp" DESTINATION include/cx COMPONENT CXTestCore)
install(FILES "${CMAKE_CURRENT_LIST_DIR}/../support/cx/test.cppm" DESTINATION share/cx/modules COMPONENT CXTestCore)
foreach(header IN ITEMS unit report runner_main parameterized merge property parameterized_property_cases named_cases
     tap_report jsonl_report junit_report matchers error_assertions fixture_hooks event_listener scoped_fixture
     parameterized_named_fixture short_macros capture_streams)
    install(FILES "${CMAKE_CURRENT_LIST_DIR}/../support/cx/test/${header}.hpp" DESTINATION include/cx/test COMPONENT CXTestCore)
endforeach()
install(DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/../support/cx/test/detail/" DESTINATION include/cx/test/detail COMPONENT CXTestCore FILES_MATCHING PATTERN "*.hpp")
