# SPDX-License-Identifier: Apache-2.0
add_library(cx-fmt-implementation STATIC
  src/native_toml_source.cpp src/native_toml_lexer.cpp src/native_toml_scalar.cpp src/native_toml_tree.cpp
  src/native_toml_parser_internal.cpp src/native_toml_value.cpp src/native_toml_parser.cpp
  src/cxfmt_cpp2_parameter_modes.cpp src/cxfmt_cpp2_import_layout.cpp src/cxfmt_cpp2_contract_layout.cpp src/cxfmt_cpp29_requires_groups.cpp src/cxfmt_preprocessor_layout.cpp src/cxfmt_module_imports.cpp src/cxfmt_initializer_layout.cpp
  src/cxfmt_range_edits.cpp src/cxfmt_capnp_annotations.cpp src/cxfmt_cpp2.cpp src/cxfmt.cpp src/cxfmt_lexer.cpp src/cxfmt_cpp.cpp src/cxfmt_cpp_contract_layout.cpp src/cxfmt_toml.cpp src/cxfmt_capnp.cpp src/cxfmt_json_layout.cpp src/cxfmt_markdown.cpp
  src/cxfmt_editorconfig.cpp src/cxfmt_editorconfig_path.cpp src/cxfmt_includes.cpp)
target_compile_features(cx-fmt-implementation PUBLIC cxx_std_23)
target_include_directories(cx-fmt-implementation PUBLIC src)
target_include_directories(cx-fmt-implementation SYSTEM PRIVATE third_party/include)
add_library(CX::FMT ALIAS cx-fmt-implementation)

add_executable(cxfmt src/cxfmt_main.cpp)
target_link_libraries(cxfmt PRIVATE CX::FMT)
target_include_directories(cxfmt PRIVATE support)
target_include_directories(cxfmt SYSTEM PRIVATE third_party/include)
install(TARGETS cxfmt RUNTIME DESTINATION bin COMPONENT Runtime)

add_library(cx-lint-implementation STATIC
  src/cxlint_local_reference_origin.cpp src/cxlint_nodiscard_contract.cpp
  src/cxlint_rule_scope_filters.cpp src/cxlint_lowir_region_rules.cpp src/cxlint_return_pointer_origin.cpp src/cxlint_noexcept_facts.cpp src/cxlint_resource_escape_facts.cpp src/cxlint.cpp src/cxlint_lexer.cpp src/cxlint_style.cpp src/cxlint_arithmetic.cpp
  src/cxlint_control.cpp src/cxlint_local.cpp src/cxlint_edits.cpp src/cxlint_typed_rules.cpp src/cxlint_lifetime_rules.cpp)
target_compile_features(cx-lint-implementation PUBLIC cxx_std_23)
target_include_directories(cx-lint-implementation PUBLIC src)
add_library(CX::Lint ALIAS cx-lint-implementation)
add_executable(cxlint src/cxlint_main.cpp src/cxlint_fact_import.cpp src/cxlint_analyzer_report_import.cpp)
target_link_libraries(cxlint PRIVATE CX::Lint)
target_include_directories(cxlint PRIVATE src support third_party/include)
install(TARGETS cxlint RUNTIME DESTINATION bin COMPONENT Runtime)

target_sources(cx PRIVATE
  src/cxfmt_command.cpp
  src/cxlint_command.cpp src/cxlint_facts.cpp
  src/editor_selection_ranges.cpp src/editor_cxlsp.cpp src/editor_local_facts.cpp src/editor_tool_hooks.cpp
  src/editor_folding_ranges.cpp src/editor_type_fact_hover.cpp src/editor_workspace_edits.cpp)
target_link_libraries(cx PRIVATE CX::FMT CX::Lint)
target_sources(cx PRIVATE
  src/msvc_module_partitions.cpp src/msvc_dependency_context.cpp
  src/msvc_dependency_integration.cpp src/msvc_pe_runtime_selection.cpp
  src/msvc_pch_configuration.cpp src/cps_native_module_requirements.cpp
  src/cps_native_component_runtime.cpp src/cps_install_package_layout.cpp
  src/cps_install_delivery.cpp src/cps_conditional_usage.cpp)
target_sources(cx PRIVATE src/msvc_artifacts.cpp src/cps_native_install_runtime.cpp src/cps_workspace_observed.cpp)
target_sources(cx PRIVATE src/msvc_native_diagnostic_links.cpp src/msvc_config_material_roles.cpp)
target_sources(cx PRIVATE src/msvc_incremental_explain.cpp src/msvc_compile_context_for_editor.cpp src/msvc_project_changed_inputs.cpp src/msvc_dependency_report_merge.cpp src/native_toolchain_context_selection.cpp src/msvc_project_include_context.cpp src/msvc_link_argument_roles.cpp src/editor_msvc_report_context.cpp)

target_sources(cx PRIVATE src/cxdap_session.cpp src/cxdap_command.cpp src/cxdap_ipc.cpp src/cxdbg_output.cpp src/cxdbg_cli.cpp src/cxdbg_platform.cpp)
target_sources(cx PRIVATE src/editor_ipc.cpp)
if(TARGET CX::IPC)
  target_compile_definitions(cx PRIVATE CX_HAS_IPC=1)
  target_link_libraries(cx PRIVATE CX::IPC)
endif()
target_sources(cx PRIVATE src/cxdbg_dwarf_abbrev.cpp src/cxdbg_pdb_msf.cpp src/cxdbg_codeview_lines.cpp src/cxdbg_pe_debug.cpp src/cxdbg_pe_exports.cpp src/cxdbg_dwarf_ranges.cpp src/cxdbg_elf_sections.cpp src/cxdbg_dwarf_lines.cpp src/cxdbg_pdb_dbi.cpp src/cxdbg_values.cpp src/cxdbg_materials.cpp src/cxdbg_symbols_command.cpp src/ninja_dyndep.cpp)
target_sources(cx PRIVATE src/cxlint_fact_import.cpp src/cxlint_analyzer_report_import.cpp)
target_sources(cx PRIVATE src/ipc_command.cpp)
target_sources(cx PRIVATE
  src/editor_dap_source_mapping.cpp
  src/cxdbg_dwarf_die_index.cpp
  src/cxdbg_dwarf_frame_locals.cpp
  src/cxdbg_pdb_symbol_lookup.cpp
  src/cxdbg_symbol_queries.cpp
  src/cxdbg_dwarf_scope_types.cpp
  src/cxdbg_dwarf_address_table.cpp src/cxdbg_dwarf_string_offsets.cpp
  src/cxdbg_pdb_public_symbols.cpp src/cxdbg_pdb_type_records.cpp src/cxdbg_pe_section_address.cpp
  src/cxdbg_source_breakpoint_plan.cpp src/cxdbg_value_rendering_core.cpp
  src/cxdap_breakpoint_locations.cpp src/cxdap_loaded_sources.cpp)
