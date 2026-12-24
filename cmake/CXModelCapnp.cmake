# SPDX-License-Identifier: Apache-2.0
include_guard(GLOBAL)
get_filename_component(CX_MODEL_CAPNP_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
option(CX_MODEL_CAPNP_BUILD_TESTS "Build local model/Capnp unit sources" OFF)
option(CX_MODEL_CAPNP_BUILD_EXAMPLES "Build the native owning-model example" OFF)
option(CX_MODEL_CAPNP_BUILD_MODULES "Build named C++ model module interfaces (CMake 3.28+)" OFF)
option(CX_MODEL_CAPNP_ENABLE_STREAMS "Build the optional standard-stream adapter" OFF)
option(CX_MODEL_CAPNP_BUILD_ARTIFACTS "Build the CX artifact-report JSON/wire adapter" OFF)
option(CX_MODEL_CAPNP_BUILD_GPUI_EXAMPLE "Build the GPUI owning artifact-state example" OFF)
add_library(cx-model-native INTERFACE)
add_library(CX::ModelNative ALIAS cx-model-native)
set_target_properties(cx-model-native PROPERTIES EXPORT_NAME ModelNative)
target_compile_features(cx-model-native INTERFACE cxx_std_23)
target_include_directories(cx-model-native INTERFACE
    $<BUILD_INTERFACE:${CX_MODEL_CAPNP_ROOT}/support>
    $<BUILD_INTERFACE:${CX_MODEL_CAPNP_ROOT}/examples/core-next/compat>
    $<INSTALL_INTERFACE:include>)
add_library(cx-model-capnp STATIC "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp.cpp" "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_pointer_copy.cpp" "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_message_sequence.cpp")
add_library(CX::ModelCapnp ALIAS cx-model-capnp)
set_target_properties(cx-model-capnp PROPERTIES EXPORT_NAME ModelCapnp)
target_compile_features(cx-model-capnp PUBLIC cxx_std_23)
target_include_directories(cx-model-capnp PUBLIC
    $<BUILD_INTERFACE:${CX_MODEL_CAPNP_ROOT}/support> $<INSTALL_INTERFACE:include>)
add_library(cx-model-capnp-binding INTERFACE)
add_library(CX::ModelCapnpBinding ALIAS cx-model-capnp-binding)
set_target_properties(cx-model-capnp-binding PROPERTIES EXPORT_NAME ModelCapnpBinding)
target_link_libraries(cx-model-capnp-binding INTERFACE cx-model-native cx-model-capnp)
if(CX_MODEL_CAPNP_ENABLE_STREAMS OR CX_MODEL_CAPNP_BUILD_TESTS)
    add_library(cx-model-capnp-stream STATIC "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_stream.cpp")
    add_library(CX::ModelCapnpStream ALIAS cx-model-capnp-stream)
    set_target_properties(cx-model-capnp-stream PROPERTIES EXPORT_NAME ModelCapnpStream)
    target_link_libraries(cx-model-capnp-stream PUBLIC cx-model-capnp)
    add_library(cx-model-capnp-bound-stream INTERFACE)
    add_library(CX::ModelCapnpBoundStream ALIAS cx-model-capnp-bound-stream)
    set_target_properties(cx-model-capnp-bound-stream PROPERTIES EXPORT_NAME ModelCapnpBoundStream)
    target_link_libraries(cx-model-capnp-bound-stream INTERFACE cx-model-capnp-stream cx-model-capnp-binding)
    install(TARGETS cx-model-capnp-bound-stream EXPORT CXModelCapnpBoundStreamTargets COMPONENT CXModelCapnpBindings)
    install(EXPORT CXModelCapnpBoundStreamTargets NAMESPACE CX:: FILE CXModelCapnpBoundStreamTargets.cmake DESTINATION lib/cmake/CXModelCapnp COMPONENT CXModelCapnpBindings)
    install(FILES "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_bound_stream.hpp" DESTINATION include/cx/model COMPONENT CXModelCapnpBindings)
    install(FILES "${CX_MODEL_CAPNP_ROOT}/support/cx/model.capnp.bound_stream.cppm" DESTINATION share/cx-model/modules COMPONENT CXModelCapnpBindings)
endif()
if(CX_MODEL_CAPNP_BUILD_ARTIFACTS)
    add_library(cx-model-build-artifacts STATIC "${CX_MODEL_CAPNP_ROOT}/src/capnp_artifacts.cpp")
    add_library(CX::ModelBuildArtifacts ALIAS cx-model-build-artifacts)
    set_target_properties(cx-model-build-artifacts PROPERTIES EXPORT_NAME ModelBuildArtifacts)
    target_link_libraries(cx-model-build-artifacts PUBLIC cx-model-capnp-binding)
    target_include_directories(cx-model-build-artifacts PUBLIC
        $<BUILD_INTERFACE:${CX_MODEL_CAPNP_ROOT}/src>
        $<BUILD_INTERFACE:${CX_MODEL_CAPNP_ROOT}/third_party/include> $<INSTALL_INTERFACE:include>)
endif()
if(CX_MODEL_CAPNP_BUILD_MODULES)
    add_library(cx-model-native-module STATIC)
    target_sources(cx-model-native-module PUBLIC FILE_SET CXX_MODULES FILES "${CX_MODEL_CAPNP_ROOT}/support/cx/model.cppm")
    target_link_libraries(cx-model-native-module PUBLIC cx-model-native)
    add_library(cx-model-capnp-module STATIC)
    target_sources(cx-model-capnp-module PUBLIC FILE_SET CXX_MODULES FILES "${CX_MODEL_CAPNP_ROOT}/support/cx/model.capnp.cppm")
    target_link_libraries(cx-model-capnp-module PUBLIC cx-model-capnp)
    add_library(cx-model-capnp-binding-module STATIC)
    target_sources(cx-model-capnp-binding-module PUBLIC FILE_SET CXX_MODULES FILES "${CX_MODEL_CAPNP_ROOT}/support/cx/model.capnp.binding.cppm")
    target_link_libraries(cx-model-capnp-binding-module PUBLIC cx-model-native-module cx-model-capnp-module cx-model-capnp-binding)
    add_library(CX::ModelNativeModule ALIAS cx-model-native-module)
    add_library(CX::ModelCapnpModule ALIAS cx-model-capnp-module)
    add_library(CX::ModelCapnpBindingModule ALIAS cx-model-capnp-binding-module)
    if(TARGET cx-model-capnp-stream)
        add_library(cx-model-capnp-stream-module STATIC)
        target_sources(cx-model-capnp-stream-module PUBLIC FILE_SET CXX_MODULES FILES "${CX_MODEL_CAPNP_ROOT}/support/cx/model.capnp.stream.cppm")
        target_link_libraries(cx-model-capnp-stream-module PUBLIC cx-model-capnp-module cx-model-capnp-stream)
        add_library(CX::ModelCapnpStreamModule ALIAS cx-model-capnp-stream-module)
        add_library(cx-model-capnp-bound-stream-module STATIC)
        target_sources(cx-model-capnp-bound-stream-module PUBLIC FILE_SET CXX_MODULES FILES "${CX_MODEL_CAPNP_ROOT}/support/cx/model.capnp.bound_stream.cppm")
        target_link_libraries(cx-model-capnp-bound-stream-module PUBLIC cx-model-capnp-stream-module cx-model-capnp-binding-module cx-model-capnp-bound-stream)
        add_library(CX::ModelCapnpBoundStreamModule ALIAS cx-model-capnp-bound-stream-module)
    endif()
endif()
if(CX_MODEL_CAPNP_BUILD_TESTS)
    enable_testing()
    foreach(name IN ITEMS wire builder stream model)
        add_executable(cx-model-capnp-${name}-unit "${CX_MODEL_CAPNP_ROOT}/tests/model-capnp/${name}_unit.cpp")
        target_link_libraries(cx-model-capnp-${name}-unit PRIVATE cx-model-capnp-binding)
        add_test(NAME cx-model-capnp-${name} COMMAND cx-model-capnp-${name}-unit)
    endforeach()
    target_link_libraries(cx-model-capnp-stream-unit PRIVATE cx-model-capnp-stream)
    if(TARGET cx-model-build-artifacts)
        add_executable(cx-model-capnp-artifacts-unit "${CX_MODEL_CAPNP_ROOT}/tests/model-capnp/artifacts_unit.cpp")
        target_link_libraries(cx-model-capnp-artifacts-unit PRIVATE cx-model-build-artifacts)
        add_test(NAME cx-model-capnp-artifacts COMMAND cx-model-capnp-artifacts-unit)
    endif()
endif()
if(CX_MODEL_CAPNP_BUILD_EXAMPLES)
    add_executable(cx-model-capnp-person "${CX_MODEL_CAPNP_ROOT}/examples/model-capnp-next/main.cpp")
    target_link_libraries(cx-model-capnp-person PRIVATE cx-model-capnp-binding)
    if(TARGET cx-model-capnp-binding-module)
        add_executable(cx-model-capnp-person-module "${CX_MODEL_CAPNP_ROOT}/examples/model-capnp-next/module.cpp")
        target_link_libraries(cx-model-capnp-person-module PRIVATE cx-model-capnp-binding-module)
    endif()
endif()
if(CX_MODEL_CAPNP_BUILD_GPUI_EXAMPLE)
    add_executable(cx-model-gpui-artifacts "${CX_MODEL_CAPNP_ROOT}/examples/gpui-artifacts/main.cpp")
    target_link_libraries(cx-model-gpui-artifacts PRIVATE cx-model-capnp-binding)
endif()

# Separate exports let a wire-only installation avoid JSON, streams and GPUI.
install(TARGETS cx-model-native EXPORT CXModelNativeTargets COMPONENT CXModel)
install(EXPORT CXModelNativeTargets NAMESPACE CX:: FILE CXModelNativeTargets.cmake DESTINATION lib/cmake/CXModelCapnp COMPONENT CXModel)
install(TARGETS cx-model-capnp EXPORT CXModelCapnpWireTargets ARCHIVE DESTINATION lib COMPONENT CXModelCapnp)
install(EXPORT CXModelCapnpWireTargets NAMESPACE CX:: FILE CXModelCapnpWireTargets.cmake DESTINATION lib/cmake/CXModelCapnp COMPONENT CXModelCapnp)
install(TARGETS cx-model-capnp-binding EXPORT CXModelCapnpBindingTargets COMPONENT CXModelCapnpBindings)
install(EXPORT CXModelCapnpBindingTargets NAMESPACE CX:: FILE CXModelCapnpBindingTargets.cmake DESTINATION lib/cmake/CXModelCapnp COMPONENT CXModelCapnpBindings)
install(FILES "${CX_MODEL_CAPNP_ROOT}/support/cx/model.hpp" DESTINATION include/cx COMPONENT CXModel)
install(FILES
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/fields.hpp" "${CX_MODEL_CAPNP_ROOT}/support/cx/model/codec.hpp"
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/schema.hpp" "${CX_MODEL_CAPNP_ROOT}/support/cx/model/names.inc"
    DESTINATION include/cx/model COMPONENT CXModel)
install(FILES "${CX_MODEL_CAPNP_ROOT}/examples/core-next/compat/cx/json.hpp" DESTINATION include/cx COMPONENT CXModel)
install(FILES "${CX_MODEL_CAPNP_ROOT}/support/cx/model.cppm" DESTINATION share/cx-model/modules COMPONENT CXModel)
install(FILES "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp.hpp" "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_pointer_copy.hpp" "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_message_sequence.hpp" DESTINATION include/cx/model COMPONENT CXModelCapnp)
install(FILES "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp/names.inc" DESTINATION include/cx/model/capnp COMPONENT CXModelCapnp)
install(DIRECTORY "${CX_MODEL_CAPNP_ROOT}/support/cx/core/" DESTINATION include/cx/core COMPONENT CXModelCapnp FILES_MATCHING PATTERN "*.hpp" PATTERN "*.inc")
install(FILES "${CX_MODEL_CAPNP_ROOT}/support/cx/model.capnp.cppm" DESTINATION share/cx-model/modules COMPONENT CXModelCapnp)
install(FILES "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_model.hpp" "${CX_MODEL_CAPNP_ROOT}/support/cx/model/build_artifacts.hpp" DESTINATION include/cx/model COMPONENT CXModelCapnpBindings)
install(FILES "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp/binding_names.inc" DESTINATION include/cx/model/capnp COMPONENT CXModelCapnpBindings)
install(FILES "${CX_MODEL_CAPNP_ROOT}/support/cx/model.capnp.binding.cppm" DESTINATION share/cx-model/modules COMPONENT CXModelCapnpBindings)
install(FILES "${CX_MODEL_CAPNP_ROOT}/schemas/cx-build-artifacts.capnp" DESTINATION share/cx-model/schemas COMPONENT CXModelCapnpBindings)
if(TARGET cx-model-capnp-stream)
    install(TARGETS cx-model-capnp-stream EXPORT CXModelCapnpStreamTargets ARCHIVE DESTINATION lib COMPONENT CXModelCapnpStreams)
    install(EXPORT CXModelCapnpStreamTargets NAMESPACE CX:: FILE CXModelCapnpStreamTargets.cmake DESTINATION lib/cmake/CXModelCapnp COMPONENT CXModelCapnpStreams)
    install(FILES "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_stream.hpp" DESTINATION include/cx/model COMPONENT CXModelCapnpStreams)
    install(FILES "${CX_MODEL_CAPNP_ROOT}/support/cx/model.capnp.stream.cppm" DESTINATION share/cx-model/modules COMPONENT CXModelCapnpStreams)
endif()
if(TARGET cx-model-build-artifacts)
    install(TARGETS cx-model-build-artifacts EXPORT CXModelBuildArtifactsTargets ARCHIVE DESTINATION lib COMPONENT CXModelBuildArtifacts)
    install(EXPORT CXModelBuildArtifactsTargets NAMESPACE CX:: FILE CXModelBuildArtifactsTargets.cmake DESTINATION lib/cmake/CXModelCapnp COMPONENT CXModelBuildArtifacts)
    install(FILES "${CX_MODEL_CAPNP_ROOT}/src/capnp_artifacts.hpp" DESTINATION include/cx/model COMPONENT CXModelBuildArtifacts)
    install(FILES "${CX_MODEL_CAPNP_ROOT}/third_party/include/nlohmann/json.hpp" DESTINATION include/nlohmann COMPONENT CXModelBuildArtifacts)
endif()
foreach(component IN ITEMS CXModel CXModelCapnp CXModelCapnpBindings CXModelCapnpStreams CXModelBuildArtifacts)
    install(FILES "${CX_MODEL_CAPNP_ROOT}/cmake/CXModelCapnpConfig.cmake" DESTINATION lib/cmake/CXModelCapnp COMPONENT ${component})
endforeach()

include("${CMAKE_CURRENT_LIST_DIR}/CXModelCapnpSchemaLibrary.cmake")
add_library(cx-model-capnp-rpc STATIC
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_local_rpc.cpp"
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_pipeline.cpp"
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_local_pipeline.cpp"
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_pipeline_results.cpp"
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_rpc_refs.cpp"
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_rpc_batch.cpp"
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_rpc_deadline.cpp"
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_local_cancel.cpp"
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_typed_local_client.cpp"
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_local_promise_fanout.cpp"
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_rpc_method_table_bridge.cpp")
add_library(CX::ModelCapnpRPC ALIAS cx-model-capnp-rpc)
set_target_properties(cx-model-capnp-rpc PROPERTIES EXPORT_NAME ModelCapnpRPC)
find_package(Threads REQUIRED)
target_link_libraries(cx-model-capnp-rpc PUBLIC cx-model-capnp-binding cx-model-capnp-schema Threads::Threads)
install(TARGETS cx-model-capnp-rpc EXPORT CXModelCapnpRPCTargets ARCHIVE DESTINATION lib COMPONENT CXModelCapnpRPC)
install(EXPORT CXModelCapnpRPCTargets NAMESPACE CX:: FILE CXModelCapnpRPCTargets.cmake
    DESTINATION lib/cmake/CXModelCapnp COMPONENT CXModelCapnpRPC)
foreach(_name IN ITEMS capnp_rpc capnp_capabilities capnp_dispatch capnp_questions capnp_local_transport
    capnp_local_rpc capnp_service_binding capnp_service_router capnp_pipeline capnp_local_pipeline
    capnp_rpc_refs capnp_rpc_batch capnp_rpc_deadline capnp_local_cancel capnp_capability_table
    capnp_pipeline_results capnp_typed_local_client capnp_local_promise_fanout capnp_rpc_method_table_bridge)
    install(FILES "${CX_MODEL_CAPNP_ROOT}/support/cx/model/${_name}.hpp" DESTINATION include/cx/model COMPONENT CXModelCapnpRPC)
endforeach()
install(FILES "${CX_MODEL_CAPNP_ROOT}/support/cx/model.capnp.rpc.cppm" DESTINATION share/cx-model/modules COMPONENT CXModelCapnpRPC)
install(FILES "${CX_MODEL_CAPNP_ROOT}/cmake/CXModelCapnpConfig.cmake" DESTINATION lib/cmake/CXModelCapnp COMPONENT CXModelCapnpRPC)
if(CX_MODEL_CAPNP_BUILD_MODULES)
    add_library(cx-model-capnp-rpc-module STATIC)
    target_sources(cx-model-capnp-rpc-module PUBLIC FILE_SET CXX_MODULES FILES
        "${CX_MODEL_CAPNP_ROOT}/support/cx/model.capnp.rpc.cppm")
    target_link_libraries(cx-model-capnp-rpc-module PUBLIC cx-model-capnp-binding-module cx-model-capnp-rpc)
    add_library(CX::ModelCapnpRPCModule ALIAS cx-model-capnp-rpc-module)
    if(CX_MODEL_CAPNP_BUILD_TESTS)
        add_executable(cx-model-capnp-rpc-module-unit "${CX_MODEL_CAPNP_ROOT}/tests/model-capnp/rpc_workflow_module_unit.cpp")
        target_link_libraries(cx-model-capnp-rpc-module-unit PRIVATE cx-model-capnp-rpc-module)
        add_test(NAME cx-model-capnp-rpc-module COMMAND cx-model-capnp-rpc-module-unit)
    endif()
endif()
if(CX_MODEL_CAPNP_BUILD_TESTS)
    foreach(_name IN ITEMS capnp_model_nested_descriptors capnp_model_input_errors capnp_dynamic_patch
        capnp_typed_local_client capnp_local_promise_fanout capnp_rpc_method_table_bridge capnp_model_workflow)
        add_executable(cx-model-${_name}-unit "${CX_MODEL_CAPNP_ROOT}/tests/${_name}.cpp")
        target_link_libraries(cx-model-${_name}-unit PRIVATE cx-model-capnp-rpc cx-model-capnp-schema)
        if(MSVC)
            target_compile_options(cx-model-${_name}-unit PRIVATE /UNDEBUG)
        else()
            target_compile_options(cx-model-${_name}-unit PRIVATE -UNDEBUG)
        endif()
        add_test(NAME cx-model-${_name} COMMAND cx-model-${_name}-unit)
    endforeach()
endif()

add_library(cx-model-capnp-standard-rpc STATIC
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_rpc_capability_word.cpp"
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_rpc_content_copy.cpp"
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_rpc_wire_control.cpp"
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_rpc_wire_target.cpp"
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_rpc_wire_payload.cpp"
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_rpc_wire_call.cpp"
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_rpc_wire_return.cpp"
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_rpc_wire_message.cpp"
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_rpc_standard_questions.cpp"
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_rpc_standard_stream.cpp"
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_rpc_standard_client.cpp"
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_rpc_standard_dispatch.cpp"
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_rpc_standard_local_session.cpp"
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_rpc_result_capability_path.cpp"
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_rpc_standard_export_payload.cpp"
)
add_library(CX::ModelCapnpStandardRPC ALIAS cx-model-capnp-standard-rpc)
set_target_properties(cx-model-capnp-standard-rpc PROPERTIES EXPORT_NAME ModelCapnpStandardRPC)
target_link_libraries(cx-model-capnp-standard-rpc PUBLIC cx-model-capnp-rpc cx-model-capnp)
install(TARGETS cx-model-capnp-standard-rpc EXPORT CXModelCapnpStandardRPCTargets ARCHIVE DESTINATION lib COMPONENT CXModelCapnpStandardRPC)
install(EXPORT CXModelCapnpStandardRPCTargets NAMESPACE CX:: FILE CXModelCapnpStandardRPCTargets.cmake
    DESTINATION lib/cmake/CXModelCapnp COMPONENT CXModelCapnpStandardRPC)
foreach(_name IN ITEMS capnp_rpc_capability_word capnp_rpc_content_copy capnp_rpc_wire_control capnp_rpc_wire_target capnp_rpc_wire_payload capnp_rpc_wire_call capnp_rpc_wire_return capnp_rpc_wire_message capnp_rpc_standard_questions capnp_rpc_standard_stream capnp_rpc_standard_client capnp_rpc_standard_dispatch capnp_rpc_standard_local_session capnp_rpc_standard_export_payload capnp_rpc_result_capability_path capnp_rpc_wire_contract)
    install(FILES "${CX_MODEL_CAPNP_ROOT}/support/cx/model/${_name}.hpp" DESTINATION include/cx/model COMPONENT CXModelCapnpStandardRPC)
endforeach()
install(FILES "${CX_MODEL_CAPNP_ROOT}/support/cx/model.capnp.standard.rpc.cppm" DESTINATION share/cx-model/modules COMPONENT CXModelCapnpStandardRPC)
install(FILES "${CX_MODEL_CAPNP_ROOT}/cmake/CXModelCapnpConfig.cmake" DESTINATION lib/cmake/CXModelCapnp COMPONENT CXModelCapnpStandardRPC)
if(CX_MODEL_CAPNP_BUILD_MODULES)
    add_library(cx-model-capnp-standard-rpc-module STATIC)
    target_sources(cx-model-capnp-standard-rpc-module PUBLIC FILE_SET CXX_MODULES FILES "${CX_MODEL_CAPNP_ROOT}/support/cx/model.capnp.standard.rpc.cppm")
    target_link_libraries(cx-model-capnp-standard-rpc-module PUBLIC cx-model-capnp-rpc-module cx-model-capnp-standard-rpc)
    add_library(CX::ModelCapnpStandardRPCModule ALIAS cx-model-capnp-standard-rpc-module)
endif()
if(CX_MODEL_CAPNP_BUILD_EXAMPLES)
    add_executable(cx-ipc-capnp-standard-example "${CX_MODEL_CAPNP_ROOT}/examples/ipc-capnp-standard/main.cpp")
    target_link_libraries(cx-ipc-capnp-standard-example PRIVATE cx-model-capnp-standard-rpc)
endif()
