# SPDX-License-Identifier: Apache-2.0
include_guard(GLOBAL)
set(_cx_schema_sources
  capnp_evolution capnp_schema_field_lookup capnp_schema_declaration_query capnp_dynamic_path capnp_dynamic_union_patch capnp_schema_enum_lookup capnp_schema_defaults_query capnp_schema_json capnp_dynamic_write capnp_dynamic_read
  capnp_dynamic_list_edit capnp_schema_dependency_query capnp_schema_method_lookup capnp_schema_list_element
  capnp_schema_constants capnp_codegen_index capnp_interface_index capnp_schema_docs
  capnp_schema_bundle capnp_pointer_constants capnp_module_codegen capnp_struct_list_builder
  capnp_generated_files capnp_descriptor_schema_emit capnp_dynamic_union_selection
  capnp_interface_dispatch_table capnp_model_aliases capnp_model_nested_descriptors
  capnp_model_input_errors capnp_dynamic_patch capnp_dynamic_list_stream capnp_field_evolution_plan capnp_schema capnp_specialize
  capnp_schema_codegen capnp_schema_emit capnp_schema_layout capnp_bound_codegen
  capnp_import_graph capnp_interface capnp_interface_codegen capnp_import_types capnp_link_imports)
set(_cx_schema_files)
set(_cx_schema_headers)
foreach(_name IN LISTS _cx_schema_sources)
  list(APPEND _cx_schema_files "${CX_MODEL_CAPNP_ROOT}/support/cx/model/${_name}.cpp")
  list(APPEND _cx_schema_headers "${CX_MODEL_CAPNP_ROOT}/support/cx/model/${_name}.hpp")
endforeach()
add_library(cx-model-capnp-schema STATIC ${_cx_schema_files})
add_library(CX::ModelCapnpSchema ALIAS cx-model-capnp-schema)
set_target_properties(cx-model-capnp-schema PROPERTIES EXPORT_NAME ModelCapnpSchema)
target_compile_features(cx-model-capnp-schema PUBLIC cxx_std_23)
target_include_directories(cx-model-capnp-schema PUBLIC
  $<BUILD_INTERFACE:${CX_MODEL_CAPNP_ROOT}/support> $<INSTALL_INTERFACE:include>)
target_link_libraries(cx-model-capnp-schema PUBLIC CX::ModelCapnp CX::ModelNative)
install(TARGETS cx-model-capnp-schema EXPORT CXModelCapnpSchemaTargets
  ARCHIVE DESTINATION lib COMPONENT CXModelCapnpSchema)
install(EXPORT CXModelCapnpSchemaTargets NAMESPACE CX:: FILE CXModelCapnpSchemaTargets.cmake
  DESTINATION lib/cmake/CXModelCapnp COMPONENT CXModelCapnpSchema)
install(FILES ${_cx_schema_headers}
  "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_model_schema.hpp"
  "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_dynamic_path.hpp"
  "${CX_MODEL_CAPNP_ROOT}/support/cx/model/capnp_schema_tools.hpp"
  DESTINATION include/cx/model COMPONENT CXModelCapnpSchema)
install(FILES "${CX_MODEL_CAPNP_ROOT}/cmake/CXModelCapnpConfig.cmake"
  DESTINATION lib/cmake/CXModelCapnp COMPONENT CXModelCapnpSchema)
install(FILES "${CX_MODEL_CAPNP_ROOT}/support/cx/model.capnp.schema.cppm"
  DESTINATION share/cx-model/modules COMPONENT CXModelCapnpSchema)
if(CX_MODEL_CAPNP_BUILD_MODULES)
  add_library(cx-model-capnp-schema-module STATIC)
  target_sources(cx-model-capnp-schema-module PUBLIC FILE_SET CXX_MODULES FILES
    "${CX_MODEL_CAPNP_ROOT}/support/cx/model.capnp.schema.cppm")
  target_link_libraries(cx-model-capnp-schema-module PUBLIC cx-model-capnp-schema
    cx-model-native-module cx-model-capnp-module)
  add_library(CX::ModelCapnpSchemaModule ALIAS cx-model-capnp-schema-module)
  if(CX_MODEL_CAPNP_BUILD_TESTS)
    add_executable(cx-model-capnp-schema-list-module-unit
      "${CX_MODEL_CAPNP_ROOT}/tests/model-capnp/list_stream_module_unit.cpp")
    target_link_libraries(cx-model-capnp-schema-list-module-unit PRIVATE cx-model-capnp-schema-module)
    add_test(NAME cx-model-capnp-schema-list-module COMMAND cx-model-capnp-schema-list-module-unit)
    add_executable(cx-model-capnp-schema-field-module-unit
      "${CX_MODEL_CAPNP_ROOT}/tests/model-capnp/schema_field_lookup_module_unit.cpp")
    target_link_libraries(cx-model-capnp-schema-field-module-unit PRIVATE CX::ModelCapnpSchemaModule)
    add_test(NAME cx-model-capnp-schema-field-module COMMAND cx-model-capnp-schema-field-module-unit)
    add_executable(cx-model-capnp-schema-enum-default-union-module-unit
      "${CX_MODEL_CAPNP_ROOT}/tests/model-capnp/schema_enum_default_union_module_unit.cpp")
    target_link_libraries(cx-model-capnp-schema-enum-default-union-module-unit PRIVATE CX::ModelCapnpSchemaModule)
    add_test(NAME cx-model-capnp-schema-enum-default-union-module COMMAND cx-model-capnp-schema-enum-default-union-module-unit)
    add_executable(cx-model-capnp-schema-list-evolution-module-unit
      "${CX_MODEL_CAPNP_ROOT}/tests/model-capnp/schema_list_evolution_module_unit.cpp")
    target_link_libraries(cx-model-capnp-schema-list-evolution-module-unit PRIVATE CX::ModelCapnpSchemaModule)
    add_test(NAME cx-model-capnp-schema-list-evolution-module COMMAND cx-model-capnp-schema-list-evolution-module-unit)
  endif()
endif()
