// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "catalog_collect.hpp"

namespace cx::upstream_native {

// Owns explicitly supplied repodata documents, keyed by source subdir.
// Replacing a document replaces the observation for that subdir only.
class CondaMultiPlatformCatalog {
    std::map<string, Json> documents_;
public:
    void set_repodata(const string& subdir, const Json& repodata);
    void apply_incremental(const string& subdir, const Json& patch);

    // Returns an owned copy. Unknown subdirs throw std::out_of_range.
    Json repodata(const string& subdir) const;

    // Uses the existing conda collector and its native record schema.
    CollectionResult collect(const string& registry, const string& snapshot,
                             const Bounds& bounds = {}) const;

    // Explicit withdrawal evidence, scoped by subdir and native filename.
    // Absence from a document does not create withdrawal evidence.
    Json removed() const;
};

} // namespace cx::upstream_native
