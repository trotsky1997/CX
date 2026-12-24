// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps_dependency_graph.hpp"

#include <optional>
#include <vector>

namespace cx::cps {

// All strings and JSON values are owned by the report.
struct ComponentTreeNode {
    string id;
    string package;
    string component;
    string configuration;
    bool optional = false;
    bool missing = false;
    string reason;
    bool repeated = false;
    bool cycle = false;
    bool depth_limited = false;
    Json selected = Json::object();
    std::vector<ComponentTreeNode> children;
};

struct ComponentTree {
    std::vector<ComponentTreeNode> roots;
};

struct ComponentTreeOptions {
    // Root nodes have depth zero. At this depth children are omitted.
    std::size_t max_depth = 32;
    // Bounds expansion even when the input contains a large number of roots.
    std::size_t max_nodes = 16384;
};

// Resolve the same packages and requests as dependency_graph(). Resolution
// errors are returned unchanged. A repeated node is emitted as a leaf.
Result<ComponentTree> component_tree(const std::vector<Package>& packages,
                                     const Strings& requested_components,
                                     const ResolveOptions& resolve_options = {},
                                     const ComponentTreeOptions& tree_options = {});

// Convert an already resolved dependency graph. The graph is copied into the
// report where needed; the returned tree does not reference the input JSON.
Result<ComponentTree> component_tree_from_graph(const Json& graph,
                                                const ComponentTreeOptions& options = {});

// Stable, local representation for command output and GUI consumers.
Json component_tree_json(const ComponentTree& tree);

} // namespace cx::cps
