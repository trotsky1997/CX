// SPDX-License-Identifier: Apache-2.0
#include "capnp_import_graph.hpp"

#include <functional>
#include <limits>
#include <unordered_map>
#include <utility>

namespace cx::model::capnp::schema {
namespace {
Error graph_error(Location location, std::string message) {
    return Error{location, std::move(message)};
}
}

const ImportNode* ImportGraph::find(std::string_view identity) const noexcept {
    for (const auto& node : nodes) {
        if (node.identity == identity) return &node;
    }
    return nullptr;
}

const ImportNode* ImportGraph::resolve_alias(std::string_view containing_identity,
                                             std::string_view alias) const noexcept {
    const auto owner = aliases.find(std::string(containing_identity));
    if (owner == aliases.end()) return nullptr;
    const auto entry = owner->second.find(std::string(alias));
    if (entry == owner->second.end() || entry->second >= nodes.size()) return nullptr;
    return &nodes[entry->second];
}

std::expected<ImportGraph, Error> parse_import_graph(
    std::string root_identity, std::string root_source,
    const ImportSourceLoader& loader, ImportGraphLimits limits) {
    if (root_identity.empty())
        return std::unexpected(graph_error({}, "root import identity must not be empty"));
    if (!loader)
        return std::unexpected(graph_error({}, "import source loader is required"));
    if (limits.max_files == 0)
        return std::unexpected(graph_error({}, "import graph file limit is zero"));
    if (root_source.size() > limits.max_bytes)
        return std::unexpected(graph_error({}, "import graph byte limit exceeded"));

    ImportGraph graph;
    graph.root_identity = root_identity;
    std::unordered_map<std::string, std::size_t> indices;
    std::unordered_map<std::string, unsigned char> state; // 1 active, 2 complete
    std::size_t total_bytes = root_source.size();

    auto root_parse = parse(root_source, limits.parse_limits);
    if (!root_parse) return std::unexpected(root_parse.error());
    graph.nodes.push_back(ImportNode{root_identity, std::move(root_source),
                                     std::move(*root_parse), {}});
    indices.emplace(root_identity, 0);

    std::function<std::expected<void, Error>(std::size_t, std::size_t)> visit;
    visit = [&](std::size_t node_index, std::size_t depth) -> std::expected<void, Error> {
        state[graph.nodes[node_index].identity] = 1;
        // Copy imports because adding nodes can reallocate graph.nodes.
        const auto imports = graph.nodes[node_index].document.imports;
        const auto owner_identity = graph.nodes[node_index].identity;
        for (const auto& imported : imports) {
            if (depth >= limits.max_depth)
                return std::unexpected(graph_error(imported.location,
                    "import graph depth limit exceeded"));

            auto loaded = loader(imported.path, owner_identity);
            if (!loaded) return std::unexpected(loaded.error());
            if (loaded->identity.empty())
                return std::unexpected(graph_error(imported.location,
                    "import loader returned an empty normalized identity"));

            auto found = indices.find(loaded->identity);
            std::size_t target_index;
            if (found == indices.end()) {
                if (graph.nodes.size() >= limits.max_files)
                    return std::unexpected(graph_error(imported.location,
                        "import graph file limit exceeded"));
                if (loaded->text.size() > limits.max_bytes - total_bytes)
                    return std::unexpected(graph_error(imported.location,
                        "import graph byte limit exceeded"));
                total_bytes += loaded->text.size();
                auto parsed = parse(loaded->text, limits.parse_limits);
                if (!parsed) return std::unexpected(parsed.error());
                target_index = graph.nodes.size();
                indices.emplace(loaded->identity, target_index);
                graph.nodes.push_back(ImportNode{loaded->identity, std::move(loaded->text),
                                                 std::move(*parsed), {}});
            } else {
                target_index = found->second;
            }

            const auto target_identity = graph.nodes[target_index].identity;
            auto& alias_map = graph.aliases[owner_identity];
            const auto alias_it = alias_map.find(imported.alias);
            if (alias_it != alias_map.end() && alias_it->second != target_index)
                return std::unexpected(graph_error(imported.location,
                    "import alias resolves to more than one identity"));
            alias_map[imported.alias] = target_index;
            graph.nodes[node_index].imports.push_back(ImportEdge{
                imported.alias, imported.path, target_identity, imported.location});

            const auto status = state.find(target_identity);
            if (status != state.end() && status->second == 1)
                return std::unexpected(graph_error(imported.location,
                    "cyclic import detected"));
            if (status == state.end()) {
                auto nested = visit(target_index, depth + 1);
                if (!nested) return nested;
            }
        }
        state[owner_identity] = 2;
        return {};
    };

    auto walked = visit(0, 0);
    if (!walked) return std::unexpected(walked.error());
    return graph;
}

} // namespace cx::model::capnp::schema
