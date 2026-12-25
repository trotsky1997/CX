// SPDX-License-Identifier: Apache-2.0
#include "native_capnp_generation.hpp"
#include <cx/model/capnp_link_imports.hpp>

#include <algorithm>
#include <utility>

namespace cx {
namespace {

namespace schema = model::capnp::schema;
namespace files = model::capnp::generated_files;

// Logical output paths must remain relative to their configuration directory.
bool relative_stem(const std::string& value) {
    if (value.empty() || value.front() == '/' || value.back() == '/' ||
        value.find('\\') != std::string::npos || value.find(':') != std::string::npos ||
        value.find('\0') != std::string::npos) return false;
    std::size_t start = 0;
    while (start < value.size()) {
        const auto end = value.find('/', start);
        const auto part = value.substr(start, end == std::string::npos ? end : end - start);
        if (part.empty() || part == "." || part == "..") return false;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return true;
}

std::unexpected<files::Error> planning_error(std::string message) {
    return std::unexpected(files::Error{files::PlanningError{std::move(message)}});
}

} // namespace

std::expected<NativeCapnpGenerationAction, files::Error>
plan_native_capnp_generation(const NativeCapnpGenerationOptions& options,
                             const std::string& source,
                             const schema::ImportSourceLoader& loader) {
    if (options.input.size() < 7 || !options.input.ends_with(".capnp") ||
        options.input.find('\0') != std::string::npos)
        return planning_error("An explicit .capnp input is required");
    if (!relative_stem(options.stem))
        return planning_error("Output stem must be a relative POSIX-style path");
    if (!options.configuration.empty() &&
        (!relative_stem(options.configuration) || options.configuration.find('/') != std::string::npos))
        return planning_error("Configuration must be a single relative path component");
    if (!options.emit_header && options.module_name.empty())
        return planning_error("At least one schema output must be requested");

    auto graph = schema::parse_import_graph(options.input, source, loader);
    if (!graph) return std::unexpected(files::Error{graph.error()});

    std::vector<std::string> dependencies;
    for (const auto& node : graph->nodes)
        if (node.identity != graph->root_identity) dependencies.push_back(node.identity);
    std::sort(dependencies.begin(), dependencies.end());
    dependencies.erase(std::unique(dependencies.begin(), dependencies.end()), dependencies.end());

    files::SchemaOptions native;
    native.output.stem = options.configuration.empty() ? options.stem :
        options.configuration + "/" + options.stem;
    native.output.source_identity = graph->root_identity;
    native.output.dependencies = dependencies;
    native.cpp_namespace = options.cpp_namespace;
    native.module_name = options.module_name;
    native.module_mode = options.module_mode;
    native.bound_options = options.bound_options;
    native.emit_header = options.emit_header;

    const auto root = std::find_if(graph->nodes.begin(), graph->nodes.end(),
        [&](const auto& node) { return node.identity == graph->root_identity; });
    if (root == graph->nodes.end()) return planning_error("Import graph has no root document");
    // Bound generation consumes the actual linked schema, not an unresolved
    // root AST. Standalone keeps its documented limited local-schema contract.
    std::optional<schema::Document> linked;
    if (!root->document.imports.empty() &&
        options.module_mode == schema::ModuleCodegenMode::bound) {
        auto resolved = schema::link_import_graph(*graph);
        if (!resolved) return std::unexpected(files::Error{resolved.error()});
        linked.emplace(std::move(resolved->document));
    }
    auto generated = files::plan_schema(linked ? *linked : root->document, native);
    if (!generated) return std::unexpected(generated.error());

    NativeCapnpGenerationAction action;
    action.source_identity = graph->root_identity;
    action.configuration = options.configuration;
    action.inputs.push_back(graph->root_identity);
    action.inputs.insert(action.inputs.end(), dependencies.begin(), dependencies.end());
    action.outputs = std::move(*generated);
    return action;
}

} // namespace cx
