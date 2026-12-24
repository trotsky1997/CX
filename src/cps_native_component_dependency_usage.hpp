// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps_component_tree.hpp"

#include <optional>
#include <vector>

namespace cx::cps {

// One occurrence in the resolved tree. Indices refer to the entries vector.
struct NativeComponentDependencyUsage {
    string id;
    string package;
    string component;
    string configuration;
    std::optional<std::size_t> parent;
    std::vector<std::size_t> children;
    bool optional = false;
    bool missing = false;
    string reason;
    bool repeated = false;
    bool cycle = false;
    bool depth_limited = false;
    Json selected = Json::object();
    std::optional<Json> public_component;
    // Public CPS fields retain their original values and array ordering.
    Json compile = Json::object();
    Json link = Json::object();
};

struct NativeComponentDependencyReport {
    std::vector<std::size_t> roots;
    std::vector<NativeComponentDependencyUsage> entries;
};

// Project an already resolved tree. public_packages maps exact package names
// to public CPS documents containing a components object. Supply the documents
// used for resolution, including any selected configuration data. No files or
// network resources are accessed. Missing public metadata remains absent.
NativeComponentDependencyReport native_component_dependency_usage(
    const ComponentTree& tree, const Json& public_packages);

// Owned, ordered representation. Parent and child indices preserve occurrences,
// including repeated and cyclic leaves.
Json native_component_dependency_usage_json(const NativeComponentDependencyReport& report);

} // namespace cx::cps
