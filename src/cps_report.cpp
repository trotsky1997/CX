// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

namespace cx::cps {
namespace {
string path_text(const Path& path) {
    return path.generic_string();
}
}

Json usage_json(const Usage& usage) {
    return Json{
        {"format", "cx.cps.usage/1"},
        {"includes", usage.includes},
        {"embeds", usage.embeds},
        {"definitions", usage.definitions},
        {"compile_flags", usage.compile_flags},
        {"compile_features", usage.compile_features},
        {"link_libraries", usage.link_libraries},
        {"link_flags", usage.link_flags},
        {"link_features", usage.link_features},
        {"link_languages", usage.link_languages},
        {"runtime_files", usage.runtime_files},
        {"tools", usage.tools},
        {"module_metadata", usage.module_metadata}
    };
}

Json model_work_json(const ModelWork& w) {
    return Json{{"descriptorFiles",w.descriptor_files},{"descriptorBytes",w.descriptor_bytes},
        {"jsonNodes",w.json_nodes},{"maxJsonDepth",w.max_json_depth},{"directoryEntries",w.directory_entries},
        {"components",w.components},{"configurations",w.configurations},{"requirements",w.requirements},
        {"ignoredComponents",w.ignored_components},{"componentSelections",w.component_selections},
        {"componentSelectionReuses",w.component_selection_reuses},{"platformChecks",w.platform_checks},
        {"platformReuses",w.platform_reuses},{"referenceVisits",w.reference_visits},{"dependencyEdges",w.dependency_edges}};
}
Json package_json(const Package& package) {
    return Json{
        {"format", "cx.cps.package/1"},
        {"modelScope","native-cps-model-v1"},{"work",model_work_json(package.work)},
        {"source", Json{{"descriptor", path_text(package.descriptor)}}},
        {"prefix", path_text(package.prefix)},
        {"name", package.name},
        {"cps_version", package.cps_version},
        {"version", package.version},
        {"compat_version", package.compat_version},
        {"version_schema", package.version_schema},
        {"default_components", package.default_components},
        {"configurations", package.configurations},
        {"platform", package.platform},
        {"requirements", package.requirements},
        {"components", package.components},
        {"raw", package.raw}
    };
}

} // namespace cx::cps
