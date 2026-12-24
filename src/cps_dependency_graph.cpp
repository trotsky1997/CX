// SPDX-License-Identifier: Apache-2.0
#include "cps_dependency_graph.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <tuple>

namespace cx::cps {
namespace {

struct Node {
    string package;
    string component;
    string configuration;
    Json value;
};

using NodeKey = std::tuple<string, string, string>;

NodeKey key_of(const Json& node) {
    return {node.at("package").get<string>(),
            node.at("component").get<string>(),
            node.at("configuration").get<string>()};
}

bool flag(const Json& node, const char* name) {
    return node.contains(name) && node.at(name).is_boolean() && node.at(name).get<bool>();
}

unsigned modes(const Json& node) {
    return (flag(node, "compile") ? 1u : 0u) |
           (flag(node, "link") ? 2u : 0u) |
           (flag(node, "runtime") ? 4u : 0u);
}

Result<Strings> refs(const Json& attributes, const char* field, const Path& source) {
    const auto it = attributes.find(field);
    if (it == attributes.end() || it->is_null()) return Strings{};
    if (!it->is_array())
        return std::unexpected(Error{"cps-requires", string(field) + " must be an array", source});
    Strings result;
    for (const auto& value : *it) {
        if (!value.is_string())
            return std::unexpected(Error{"cps-requires", string(field) + " requires strings", source});
        result.push_back(value.get<string>());
    }
    return result;
}

void add_edge(Json& edges, std::set<std::tuple<std::size_t, std::size_t, string, string>>& seen,
              std::size_t from, std::size_t to, const string& kind, unsigned mode) {
    if (!mode || !seen.emplace(from, to, kind,
            (mode & 1 ? "compile" : "") + ((mode & 2) ? string("link") : string{}) +
            ((mode & 4) ? string("runtime") : string{})).second) return;
    Json scopes = Json::array();
    if (mode & 1) scopes.push_back("compile");
    if (mode & 2) scopes.push_back("link");
    if (mode & 4) scopes.push_back("runtime");
    edges.push_back(Json{{"from", from}, {"to", to}, {"kind", kind}, {"scope", scopes}});
}

} // namespace

Result<Json> dependency_graph(const std::vector<Package>& packages,
                              const Strings& requested_components,
                              const ResolveOptions& options) {
    auto resolution = resolve(packages, requested_components, options);
    if (!resolution) return std::unexpected(resolution.error());

    std::vector<Node> nodes;
    std::map<NodeKey, std::size_t> indexes;
    for (const auto& selected : resolution->selected) {
        if (!selected.is_object() || !selected.contains("package") ||
            !selected.contains("component") || !selected.contains("configuration"))
            return std::unexpected(Error{"cps-graph", "resolve returned an invalid selected node", {}});
        const auto key = key_of(selected);
        indexes.emplace(key, nodes.size());
        nodes.push_back({std::get<0>(key), std::get<1>(key), std::get<2>(key), selected});
    }

    std::map<string, const Package*> package_by_name;
    for (const auto& package : packages)
        if (!package_by_name.contains(package.name)) package_by_name.emplace(package.name, &package);

    Json edges = Json::array();
    std::set<std::tuple<std::size_t, std::size_t, string, string>> seen;
    for (std::size_t from = 0; from < nodes.size(); ++from) {
        const auto package_it = package_by_name.find(nodes[from].package);
        if (package_it == package_by_name.end())
            return std::unexpected(Error{"cps-graph", "selected package is absent from inputs", {}});
        const Package& package = *package_it->second;
        const unsigned source_modes = modes(nodes[from].value);
        const Json& attributes = nodes[from].value.at("attributes");
        struct EdgeKind { const char* field; unsigned mask; const char* kind; };
        const EdgeKind kinds[] = {
            {"requires", 7u, "requires"},
            {"compile_requires", 1u, "compile_requires"},
            {"link_requires", 2u, "link_requires"},
            {"dyld_requires", 6u, "dyld_requires"}
        };
        for (const auto& kind : kinds) {
            const unsigned propagated = source_modes & kind.mask;
            if (!propagated) continue;
            auto spellings = refs(attributes, kind.field, package.descriptor);
            if (!spellings) return std::unexpected(spellings.error());
            for (const auto& spelling : *spellings) {
                auto reference = parse_component(spelling, package.name, nodes[from].configuration);
                if (!reference) return std::unexpected(reference.error());
                const auto names = reference->component.empty()
                    ? ([&]() -> Strings {
                        for (const auto& p : packages)
                            if (p.name == reference->package) return p.default_components;
                        return {};
                    })()
                    : Strings{reference->component};
                if (names.empty())
                    return std::unexpected(Error{"cps-graph", "resolved dependency has no default component", package.descriptor});
                for (const auto& name : names) {
                    string configuration = reference->configuration;
                    if (configuration.empty()) {
                        // Resolve applies the first configured preference, then the
                        // package's declared order, then select_component's singleton fallback.
                        auto candidate = std::find_if(nodes.begin(), nodes.end(), [&](const Node& n) {
                            return n.package == reference->package && n.component == name;
                        });
                        if (candidate == nodes.end())
                            return std::unexpected(Error{"cps-graph", "resolved dependency node is absent", package.descriptor});
                        configuration = candidate->configuration;
                    }
                    const auto target = indexes.find({reference->package, name, configuration});
                    if (target == indexes.end())
                        return std::unexpected(Error{"cps-graph", "resolved dependency node is absent", package.descriptor});
                    add_edge(edges, seen, from, target->second, kind.kind, propagated);
                }
            }
        }
    }

    Json graph_nodes = Json::array();
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        Json node = nodes[i].value;
        node["id"] = i;
        graph_nodes.push_back(std::move(node));
    }
    Json roots = Json::array();
    std::set<std::size_t> root_ids;
    for (const auto& spelling : requested_components) {
        auto reference = parse_component(spelling);
        if (!reference) return std::unexpected(reference.error());
        const auto names = reference->component.empty()
            ? ([&]() -> Strings {
                for (const auto& package : packages)
                    if (package.name == reference->package) return package.default_components;
                return {};
            })()
            : Strings{reference->component};
        for (const auto& name : names) {
            auto it = std::find_if(nodes.begin(), nodes.end(), [&](const Node& n) {
                return n.package == reference->package && n.component == name &&
                       (reference->configuration.empty() || n.configuration == reference->configuration);
            });
            if (it == nodes.end())
                return std::unexpected(Error{"cps-graph", "resolved root node is absent", {}});
            root_ids.insert(static_cast<std::size_t>(it - nodes.begin()));
        }
    }
    for (auto id : root_ids) roots.push_back(id);
    return Json{{"format", "cx.cps.dependency-graph/1"},
                {"order", "resolve"}, {"roots", roots}, {"nodes", graph_nodes}, {"edges", edges}};
}

} // namespace cx::cps
