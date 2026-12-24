// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "catalog_collect_delta.hpp"
namespace cx::upstream_native {
struct SnapshotDeltaOptions {
    string provider, registry, scope, snapshot, failure;
    bool failed = false;
    std::size_t max_records = 500000;
};
struct SnapshotDeltaTransition { Json state, delta; };
// Failed observations do not replace accepted records. Partial observations
// retain unobserved IDs. Withdrawals require two actual complete observations
// in the same exact provider/registry/scope boundary.
SnapshotDeltaTransition snapshot_delta_transition(const Json& state, const CollectionResult& current,
                                                  const SnapshotDeltaOptions&);
}
