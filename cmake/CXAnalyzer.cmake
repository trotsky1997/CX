# SPDX-License-Identifier: Apache-2.0
add_library(cx-analyzer STATIC
  support/cx/analyzer/context.cpp
  support/cx/analyzer/semantic_facts.cpp
  support/cx/analyzer/lowir_facts.cpp
  support/cx/analyzer/queries.cpp
  support/cx/analyzer/type_graph.cpp
  support/cx/analyzer/callable_signature.cpp
  support/cx/analyzer/type_decomposition.cpp
  support/cx/analyzer/diagnostic_policy.cpp
  support/cx/analyzer/explain_reason.cpp
  support/cx/analyzer/call_graph_query.cpp
  support/cx/analyzer/call_path_query.cpp
  support/cx/analyzer/ctu_effects.cpp
  support/cx/analyzer/coff_ctu_links.cpp
  support/cx/analyzer/atomic_observations.cpp
  support/cx/analyzer/ownership_query.cpp
  support/cx/analyzer/lowir_range_query.cpp
  support/cx/analyzer/memory_region_query.cpp
  support/cx/analyzer/type_context_query.cpp
  support/cx/analyzer/lifetime_timeline.cpp
  support/cx/analyzer/exception_flow_query.cpp
  support/cx/analyzer/semantic_entities.cpp
  support/cx/analyzer/dependency_invalidation.cpp
  support/cx/analyzer/diagnostic_related_paths.cpp
  support/cx/analyzer/constraint_query.cpp
  support/cx/analyzer/return_origin_query.cpp
  support/cx/analyzer/atomic_candidates_query.cpp
  support/cx/analyzer/lock_order_query.cpp
  support/cx/analyzer/lock_cfg_paths.cpp
  support/cx/analyzer/cleanup_exit_query.cpp
  support/cx/analyzer/direct_call_constant_query.cpp
  support/cx/analyzer/phi_edge_query.cpp
  support/cx/analyzer/direct_return_alias_query.cpp
  support/cx/analyzer/unwind_call_query.cpp
  support/cx/analyzer/call_effect_coverage_query.cpp
  support/cx/analyzer/phi_incoming_constants_query.cpp
  support/cx/analyzer/command.cpp)
add_library(CX::Analyzer ALIAS cx-analyzer)
target_compile_features(cx-analyzer PUBLIC cxx_std_23)
target_include_directories(cx-analyzer PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/support")
target_include_directories(cx-analyzer SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/third_party/include")
target_link_libraries(cx PRIVATE CX::Analyzer)
target_sources(cx PRIVATE src/cxanalyzer_command.cpp src/editor_analyzer.cpp src/analyzer_project.cpp src/analyzer_project_invalidation.cpp src/analyzer_compiler.cpp)
add_executable(cxanalyzer src/cxanalyzer_main.cpp)
target_compile_features(cxanalyzer PRIVATE cxx_std_23)
target_link_libraries(cxanalyzer PRIVATE CX::Analyzer)
if(WIN32)
  target_link_libraries(cxanalyzer PRIVATE shell32)
endif()
install(TARGETS cxanalyzer RUNTIME DESTINATION bin COMPONENT EditorTools)
install(TARGETS cx-analyzer ARCHIVE DESTINATION lib COMPONENT Development)
install(FILES support/cx/analyzer.hpp support/cx/json_profile.hpp support/cx/json_decimal.hpp support/cx/json_ascii.hpp support/cx/json_hex.hpp DESTINATION include/cx COMPONENT Development)
install(DIRECTORY support/cx/analyzer/ DESTINATION include/cx/analyzer COMPONENT Development FILES_MATCHING PATTERN "*.hpp")
install(FILES schema/analyzer-request.schema.json DESTINATION share/cx/schema COMPONENT Development)
