// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "catalog_collect_delta.hpp"

#include <vector>

namespace cx::upstream_native {

struct CanonicalScopeKey {
    string provider;
    string registry;
    string scope;

    bool empty() const noexcept {
        return provider.empty() && registry.empty() && scope.empty();
    }

    string label() const;

    bool operator==(const CanonicalScopeKey& other) const noexcept {
        return provider == other.provider &&
               registry == other.registry &&
               scope == other.scope;
    }

    bool operator<(const CanonicalScopeKey& other) const noexcept {
        if (provider != other.provider) return provider < other.provider;
        if (registry != other.registry) return registry < other.registry;
        return scope < other.scope;
    }
};

struct CollectionUnionView {
    string snapshot;
    std::vector<CollectionResult> sources;
    Json issues = Json::array();
};

// Forms an exact opaque grouping key. Registry and scope spelling/case never
// assert source equivalence or authorize cross-source withdrawal inference.
CanonicalScopeKey canonical_scope_key(string provider, string registry, string scope);
CanonicalScopeKey canonical_scope_key(const CollectionResult& result);

// Computes the delta between two combined metadata collection views, grouped by
// canonical provider + registry + scope. Delegates per-group record delta and
// withdrawal gating to collection_delta, computes unchanged records, preserves
// all individual errors/issues and snapshot IDs, and never withdraws records from
// missing or incomplete sources.
Json catalog_union_delta(const std::vector<CollectionResult>& previous,
                         const std::vector<CollectionResult>& current);

Json catalog_union_delta(const CollectionUnionView& previous,
                         const CollectionUnionView& current);

} // namespace cx::upstream_native
