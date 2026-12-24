# SPDX-License-Identifier: Apache-2.0
target_sources(cx PRIVATE
  src/catalog_collect_delta.cpp
  src/catalog_collect.cpp
  src/catalog_collect_command.cpp
  src/catalog_collect_vcpkg.cpp
  src/catalog_collect_bcr.cpp
  src/catalog_bcr_module_deps.cpp
  src/catalog_collect_xmake.cpp
  src/catalog_collect_conan.cpp
  src/catalog_collect_homebrew.cpp
  src/catalog_homebrew_bottle_variants.cpp
  src/catalog_vcpkg_version_rules.cpp
  src/catalog_winget_platform_variants.cpp
  src/catalog_collect_conda.cpp
  src/catalog_collect_winget.cpp
  src/catalog_winget_yaml_document.cpp
  src/catalog_collect_chocolatey.cpp
  src/catalog_collect_scoop.cpp
  src/catalog_collect_git.cpp
  src/native_catalog_read.cpp
  src/native_catalog_query.cpp
  src/native_catalog_store.cpp
  src/native_catalog_command.cpp
  src/native_catalog_gzip.cpp
  src/native_catalog_ingest.cpp
  src/native_catalog_diff.cpp
  src/native_catalog_graph.cpp
  src/catalog_sync.cpp
  src/catalog_local_index.cpp
  src/catalog_index_query.cpp
  src/catalog_publish.cpp
  src/catalog_update.cpp
  src/catalog_pipeline.cpp
  src/catalog_candidates.cpp
  src/catalog_native_compat.cpp
  src/catalog_flow_dispatch.cpp
  src/catalog_search_bridge.cpp
  src/catalog_registry.cpp
  src/catalog_resolution.cpp)
target_sources(cx PRIVATE src/catalog_history.cpp src/catalog_aliases.cpp
  src/catalog_shard_plan.cpp src/catalog_facets.cpp src/catalog_transitive.cpp
  src/catalog_timeline.cpp src/catalog_page.cpp)
target_sources(cx PRIVATE src/catalog_shard_reader.cpp)
target_sources(cx PRIVATE src/catalog_local_publication.cpp)
target_sources(cx PRIVATE src/catalog_gzip_writer.cpp src/catalog_compressed_plan.cpp src/catalog_publication_sync.cpp
  src/catalog_collection_bundle.cpp src/catalog_metadata_input.cpp src/catalog_union_delta.cpp)
target_sources(cx PRIVATE
  src/catalog_collect_adapters.cpp
  src/catalog_conan_variant_coordinates.cpp
  src/catalog_conan_revision_coordinates.cpp
  src/catalog_conda_repodata_incremental.cpp
  src/catalog_collection_resume_bundle.cpp
  src/catalog_vcpkg_feature_records.cpp
  src/catalog_xmake_version_coordinates.cpp
  src/catalog_homebrew_cask_coordinates.cpp
  src/catalog_homebrew_formula_sources.cpp
  src/catalog_conda_multi_platform.cpp
  src/catalog_vcpkg_version_history.cpp
  src/catalog_bcr_source_versions.cpp
  src/catalog_conda_removed_versions.cpp
  src/catalog_brew_formula_aliases.cpp
  src/catalog_winget_manifest_family.cpp
  src/catalog_conan_package_revisions.cpp
  src/catalog_scoop_arch_manifest.cpp
  src/catalog_chocolatey_nuspec_metadata.cpp)
target_sources(cx PRIVATE src/catalog_offline_query_plan.cpp src/catalog_offline_inputs.cpp src/catalog_offline_coordinate_query.cpp src/catalog_dependency_component_projection.cpp)
target_sources(cx PRIVATE src/catalog_resume_cursor.cpp src/catalog_resume_page.cpp)
target_sources(cx PRIVATE src/catalog_snapshot_delta_state.cpp)
target_sources(cx PRIVATE src/catalog_reverse_dependencies.cpp src/catalog_suggestions.cpp)
target_sources(cx PRIVATE src/catalog_provider_summary.cpp src/catalog_local_export.cpp src/catalog_package_completion.cpp)
