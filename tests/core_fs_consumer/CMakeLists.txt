# SPDX-License-Identifier: Apache-2.0
cmake_minimum_required(VERSION 3.25)
project(cx_fs_contracts LANGUAGES CXX)
enable_testing()
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/CXCoreApps.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/CXCoreFS.cmake")
foreach(test IN ITEMS core_file_identity core_file_refs core_file_random_io core_file_region
    core_atomic_stream core_durable_tree core_fs_glob core_fs_temporary core_fs_async
    core_mapped_write_unit core_fs_watch fs_file_transaction fs_watch_changes core_fs_publication_trace)
    add_executable(${test} "../${test}.cpp")
    target_link_libraries(${test} PRIVATE CX::CoreFS)
    if(test MATCHES "^(core_fs_temporary|core_durable_tree|core_fs_publication_trace)$")
        file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/scratch/${test}")
        add_test(NAME ${test} COMMAND ${test} "${CMAKE_CURRENT_BINARY_DIR}/scratch/${test}")
    else()
        add_test(NAME ${test} COMMAND ${test})
    endif()
endforeach()
