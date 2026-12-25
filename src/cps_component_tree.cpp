// SPDX-License-Identifier: Apache-2.0
#include "cps_component_tree.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <tuple>
#include <utility>

namespace cx::cps {
namespace {

Error tree_error(string message) {
    return {"cps-component-tree", std::move(message), {}};
}

string field_string(const Json& value, const char* key) {
    if (!value.is_object()) return {};
    const auto it = value.find(key);
    return it != value.end() && it->is_string() ? it->get<string>() : string{};
}

bool field_bool(const Json& value, const char* key) {
    if (!value.is_object()) return false;
    const auto it = value.find(key);
    return it != value.end() && it->is_boolean() && it->get<bool>();
}

string node_id(const Json& value) {
    if (value.is_string()) return value.get<string>();
    if (value.is_number_unsigned()) return std::to_string(value.get<std::uint64_t>());
    if (value.is_number_integer() && value.get<std::int64_t>() >= 0) return std::to_string(value.get<std::int64_t>());
    if (!value.is_object()) return {};
    for (const auto* key : {"id", "key", "name"}) {
        auto id = value.contains(key) ? node_id(value.at(key)) : string{};
        if (!id.empty()) return id;
    }
    const auto package = field_string(value, "package");
    const auto component = field_string(value, "component");
    if (!package.empty() && !component.empty()) {
        // Object-form references without explicit graph IDs must still
        // distinguish independently selected configurations. Never guess
        // one configuration from an unqualified package/component pair.
        const auto configuration = field_string(value, "configuration");
        return package + ":" + component + (configuration.empty() ? string{} : "@" + configuration);
    }
    return {};
}

struct Edge {
    string from;
    string to;
    bool optional = false;
    bool missing = false;
    string reason;
};

struct Graph {
    std::map<string, Json> nodes;
    std::map<string, std::vector<Edge>> outgoing;
    std::vector<Edge> roots;
};

Result<Edge> read_edge(const Json& value) {
    Edge edge;
    if (value.is_string() || value.is_number_integer()) {
        edge.to = node_id(value);
    } else if (value.is_object()) {
        edge.from = node_id(value.contains("from") ? value.at("from") : Json{});
        edge.to = node_id(value.contains("to") ? value.at("to") : Json{});
        if (edge.to.empty() && value.contains("target")) edge.to = node_id(value.at("target"));
        if (edge.to.empty()) edge.to = node_id(value);
        edge.optional = field_bool(value, "optional");
        edge.missing = field_bool(value, "missing");
        edge.reason = field_string(value, "reason");
    } else {
        return std::unexpected(tree_error("graph reference must be a string or object"));
    }
    if (edge.to.empty()) return std::unexpected(tree_error("graph reference has no target"));
    return edge;
}

bool edge_less(const Edge& a, const Edge& b) {
    return std::tie(a.to, a.optional, a.missing, a.reason) <
           std::tie(b.to, b.optional, b.missing, b.reason);
}

Result<Graph> read_graph(const Json& input) {
    if (!input.is_object() || !input.contains("nodes") || !input.contains("edges") ||
        !input.contains("roots"))
        return std::unexpected(tree_error("graph requires nodes, edges and roots"));
    Graph graph;
    const auto& nodes = input.at("nodes");
    auto add_node = [&](const string& id, const Json& node) -> Result<void> {
        if (id.empty() || !node.is_object())
            return std::unexpected(tree_error("graph node requires an identifier and object data"));
        if (!graph.nodes.emplace(id, node).second)
            return std::unexpected(tree_error("duplicate graph node: " + id));
        return {};
    };
    if (nodes.is_array()) {
        for (const auto& node : nodes) {
            auto added = add_node(node_id(node), node);
            if (!added) return std::unexpected(added.error());
        }
    } else if (nodes.is_object()) {
        for (auto it = nodes.begin(); it != nodes.end(); ++it) {
            auto added = add_node(it.key(), it.value());
            if (!added) return std::unexpected(added.error());
        }
    } else {
        return std::unexpected(tree_error("graph nodes must be an array or object"));
    }
    const auto& edges = input.at("edges");
    const auto& roots = input.at("roots");
    if (!edges.is_array() || !roots.is_array())
        return std::unexpected(tree_error("graph edges and roots must be arrays"));
    for (const auto& value : edges) {
        auto edge = read_edge(value);
        if (!edge) return std::unexpected(edge.error());
        if (edge->from.empty() || !graph.nodes.contains(edge->from))
            return std::unexpected(tree_error("graph edge has an unknown source"));
        graph.outgoing[edge->from].push_back(std::move(*edge));
    }
    for (const auto& value : roots) {
        auto root = read_edge(value);
        if (!root) return std::unexpected(root.error());
        graph.roots.push_back(std::move(*root));
    }
    std::sort(graph.roots.begin(), graph.roots.end(), edge_less);
    for (auto& [id, children] : graph.outgoing) {
        (void)id;
        std::sort(children.begin(), children.end(), edge_less);
    }
    return graph;
}

struct Builder {
    const Graph& graph;
    const ComponentTreeOptions& options;
    std::set<string> seen;
    std::set<string> active;
    std::size_t count = 0;

    Result<ComponentTreeNode> build(const Edge& edge, std::size_t depth) {
        if (count >= options.max_nodes)
            return std::unexpected(tree_error("component tree node limit exceeded"));
        ++count;
        ComponentTreeNode node;
        node.id = edge.to;
        node.optional = edge.optional;
        node.missing = edge.missing;
        node.reason = edge.reason;
        const auto found = graph.nodes.find(edge.to);
        if (found == graph.nodes.end()) {
            node.missing = true;
            if (node.reason.empty()) node.reason = "component is absent from the resolved graph";
            return node;
        }
        node.selected = found->second;
        node.package = field_string(node.selected, "package");
        node.component = field_string(node.selected, "component");
        node.configuration = field_string(node.selected, "configuration");
        node.missing = node.missing || field_bool(node.selected, "missing");
        if (node.reason.empty()) node.reason = field_string(node.selected, "reason");
        if (node.missing) return node;
        node.cycle = active.contains(node.id);
        node.repeated = !seen.insert(node.id).second;
        if (node.repeated) return node;
        const auto children = graph.outgoing.find(node.id);
        if (children == graph.outgoing.end() || children->second.empty()) return node;
        if (depth >= options.max_depth) {
            node.depth_limited = true;
            return node;
        }
        active.insert(node.id);
        for (const auto& child : children->second) {
            auto result = build(child, depth + 1);
            if (!result) return std::unexpected(result.error());
            node.children.push_back(std::move(*result));
        }
        active.erase(node.id);
        return node;
    }
};

Json node_json(const ComponentTreeNode& node) {
    Json children = Json::array();
    for (const auto& child : node.children) children.push_back(node_json(child));
    return Json{{"id", node.id}, {"package", node.package},
                {"component", node.component}, {"configuration", node.configuration},
                {"optional", node.optional}, {"missing", node.missing},
                {"reason", node.reason}, {"repeated", node.repeated},
                {"cycle", node.cycle}, {"depth_limited", node.depth_limited},
                {"selected", node.selected}, {"children", std::move(children)}};
}

} // namespace

Result<ComponentTree> component_tree_from_graph(const Json& input,
                                                const ComponentTreeOptions& options) {
    // Bound recursive construction, serialization and destruction independently
    // of caller-provided depth limits.
    if (options.max_depth > 256)
        return std::unexpected(tree_error("component tree depth limit exceeds 256"));
    auto graph = read_graph(input);
    if (!graph) return std::unexpected(graph.error());
    Builder builder{*graph, options, {}, {}, 0};
    ComponentTree tree;
    for (const auto& root : graph->roots) {
        auto node = builder.build(root, 0);
        if (!node) return std::unexpected(node.error());
        tree.roots.push_back(std::move(*node));
    }
    return tree;
}

Result<ComponentTree> component_tree(const std::vector<Package>& packages,
                                     const Strings& requested_components,
                                     const ResolveOptions& resolve_options,
                                     const ComponentTreeOptions& tree_options) {
    auto graph = dependency_graph(packages, requested_components, resolve_options);
    if (!graph) return std::unexpected(graph.error());
    return component_tree_from_graph(*graph, tree_options);
}

Json component_tree_json(const ComponentTree& tree) {
    Json roots = Json::array();
    for (const auto& root : tree.roots) roots.push_back(node_json(root));
    return Json{{"roots", std::move(roots)}};
}

} // namespace cx::cps
