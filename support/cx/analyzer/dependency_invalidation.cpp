// SPDX-License-Identifier: Apache-2.0
#include "dependency_invalidation.hpp"

#include <deque>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace cx::analyzer {

bool DependencyId::operator<(const DependencyId& other) const noexcept {
    return std::tie(kind, id) < std::tie(other.kind, other.id);
}

bool DependencyId::operator==(const DependencyId& other) const noexcept {
    return kind == other.kind && id == other.id;
}

DependencyInvalidation::DependencyInvalidation(const std::vector<DependencyNode>& nodes,
                                               const std::vector<DependencyEdge>& edges) {
    for (const auto& node : nodes) {
        if (node.id.id.empty())
            throw std::invalid_argument("empty dependency ID");
        switch (node.id.kind) {
        case DependencyKind::document:
        case DependencyKind::translation:
        case DependencyKind::material:
            break;
        default:
            throw std::invalid_argument("invalid dependency kind");
        }
        if (!versions_.emplace(node.id, node.version).second)
            throw std::invalid_argument("duplicate dependency ID");
    }
    for (const auto& edge : edges) {
        if (versions_.find(edge.dependent) == versions_.end() ||
            versions_.find(edge.prerequisite) == versions_.end())
            throw std::invalid_argument("undeclared dependency endpoint");
        dependents_[edge.prerequisite].insert(edge.dependent);
    }
}

InvalidationResult DependencyInvalidation::affected(const std::vector<DependencyId>& seeds,
                                                     InvalidationLimits limits) const {
    std::set<DependencyId> unique;
    for (const auto& seed : seeds) {
        if (versions_.find(seed) == versions_.end())
            throw std::invalid_argument("unknown dependency seed");
        unique.insert(seed);
    }
    if (unique.size() > limits.max_nodes)
        throw std::invalid_argument("dependency seeds exceed node limit");

    InvalidationResult result;
    result.seeds.assign(unique.begin(), unique.end());
    // Store parent indices so traversal does not copy paths at every edge.
    struct Visit {
        DependencyId id;
        std::size_t parent;
        std::size_t depth;
    };
    std::vector<Visit> visits;
    std::set<DependencyId> seen;
    for (const auto& seed : result.seeds) {
        seen.insert(seed);
        visits.push_back({seed, visits.size(), 0});
    }
    // Breadth-first traversal gives shortest reason paths. Ordered seeds and
    // adjacency make ties deterministic. Mark on discovery to handle cycles.
    for (std::size_t i = 0; i < visits.size(); ++i) {
        const auto current = visits[i];
        const auto found = dependents_.find(current.id);
        if (found == dependents_.end()) continue;
        for (const auto& next : found->second) {
            if (seen.find(next) != seen.end()) continue;
            if (current.depth >= limits.max_depth || visits.size() >= limits.max_nodes) {
                result.truncated = true;
                continue;
            }
            seen.insert(next);
            visits.push_back({next, i, current.depth + 1});
        }
    }
    result.affected.reserve(visits.size());
    for (std::size_t i = 0; i < visits.size(); ++i) {
        AffectedDependency entry{visits[i].id, {}};
        std::size_t cursor = i;
        for (;;) {
            entry.reason_path.push_back(visits[cursor].id);
            if (visits[cursor].parent == cursor) break;
            cursor = visits[cursor].parent;
        }
        // Reverse the owning path to put the changed seed first.
        for (std::size_t left = 0, right = entry.reason_path.size() - 1; left < right; ++left, --right)
            std::swap(entry.reason_path[left], entry.reason_path[right]);
        result.affected.push_back(std::move(entry));
    }
    return result;
}

InvalidationResult DependencyInvalidation::update_versions(const std::vector<DependencyNode>& updates,
                                                            InvalidationLimits limits) {
    std::set<DependencyId> supplied;
    std::vector<DependencyId> seeds;
    for (const auto& update : updates) {
        const auto found = versions_.find(update.id);
        if (found == versions_.end())
            throw std::invalid_argument("unknown dependency update");
        if (!supplied.insert(update.id).second)
            throw std::invalid_argument("duplicate dependency update");
        if (found->second != update.version) seeds.push_back(update.id);
    }
    auto result = affected(seeds, limits);
    for (const auto& update : updates) versions_.find(update.id)->second = update.version;
    return result;
}

} // namespace cx::analyzer
