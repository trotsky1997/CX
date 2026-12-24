// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace cx::analyzer {

enum class DependencyKind { document, translation, material };

// IDs are scoped by kind. The caller supplies stable, nonempty IDs.
struct DependencyId {
    DependencyKind kind;
    std::string id;

    bool operator<(const DependencyId& other) const noexcept;
    bool operator==(const DependencyId& other) const noexcept;
};

struct DependencyNode {
    DependencyId id;
    std::int64_t version;
};

// dependent requires prerequisite. Invalidation travels in the reverse direction.
struct DependencyEdge {
    DependencyId dependent;
    DependencyId prerequisite;
};

struct InvalidationLimits {
    // Both limits include seeds. Depth zero includes only seeds.
    std::size_t max_nodes = 4096;
    std::size_t max_depth = 4096;
};

struct AffectedDependency {
    DependencyId id;
    // Owning path from a changed seed to this node, following reverse edges.
    // A seed's path contains only itself.
    std::vector<DependencyId> reason_path;
};

struct InvalidationResult {
    std::vector<DependencyId> seeds;
    std::vector<AffectedDependency> affected;
    // True if a reachable node was omitted because of either limit.
    bool truncated = false;
};

// Owns the caller's declared graph and versions. No filesystem or content access.
// Construction rejects duplicate nodes and edges with undeclared endpoints.
class DependencyInvalidation {
public:
    DependencyInvalidation(const std::vector<DependencyNode>& nodes,
                           const std::vector<DependencyEdge>& edges);

    const std::map<DependencyId, std::int64_t>& versions() const noexcept { return versions_; }

    // Compute reverse reachability from explicit seeds without changing versions.
    // Unknown seeds are rejected. Duplicate seeds are treated as one.
    InvalidationResult affected(const std::vector<DependencyId>& seeds,
                                InvalidationLimits limits = {}) const;

    // Compare supplied versions with the owned versions, compute the affected
    // closure, then commit the supplied versions. Unknown or duplicate updates
    // and a node limit smaller than the number of seeds are rejected without
    // changing state. A truncated result still commits the supplied versions.
    InvalidationResult update_versions(const std::vector<DependencyNode>& updates,
                                       InvalidationLimits limits = {});

private:
    std::map<DependencyId, std::int64_t> versions_;
    std::map<DependencyId, std::set<DependencyId>> dependents_;
};

} // namespace cx::analyzer
