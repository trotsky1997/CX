# SPDX-License-Identifier: Apache-2.0
cmake_minimum_required(VERSION 3.28)
project(cx_model_public_json LANGUAGES CXX)
enable_testing()
find_package(CXModelCapnp CONFIG REQUIRED COMPONENTS Model)
foreach(test IN ITEMS model model_validator_paths model_json_admission model_installed_consumer_trace)
    add_executable(${test} "../${test}.cpp")
    target_link_libraries(${test} PRIVATE CX::ModelNative)
    if(test STREQUAL "model_installed_consumer_trace")
        add_test(NAME ${test} COMMAND ${test} "${CMAKE_CURRENT_LIST_DIR}/../../examples/cps-self/install-map.linux.json")
    else()
        add_test(NAME ${test} COMMAND ${test})
    endif()
endforeach()
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME model_installed_schema_trace COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_LIST_DIR}/../model_installed_schema_trace.py" "$<TARGET_FILE:model>"
    "${CMAKE_CURRENT_LIST_DIR}/../../schema/model-errors.schema.json")
