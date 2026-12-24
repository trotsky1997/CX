// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "catalog_collection_bundle.hpp"
#include "catalog_resume_cursor.hpp"

#include <functional>
#include <map>
#include <optional>
#include <string>

namespace cx::upstream_native {

// A caller assigns a unique key to each provider/registry/scope combination.
// Snapshot identities and page cursors are opaque caller-provided strings.
struct CatalogBundleIdentity {
    string key;
    string provider;
    string registry;
    string snapshot;
    string scope;
};

enum class CatalogBundleStatus { partial, complete, unavailable };

struct CatalogBundleProgress {
    CatalogBundleIdentity identity;
    CatalogBundleStatus status = CatalogBundleStatus::partial;
    std::uint64_t count = 0;
    // Empty string identifies the first page. nullopt denotes the end.
    std::optional<string> next = string{};
    string error;
    // Successful bundle results in page order, including manifests and issues.
    Json pages = Json::array();
    // A failed or incomplete attempt is retained separately from accepted pages.
    Json attempt = nullptr;
};

struct CatalogBundlePage {
    CatalogBundleIdentity identity;
    string cursor;
    std::optional<string> next;
    // Ordinary collect_catalog_snapshot_bundle request with explicit local sources.
    Json request;
};

class CatalogCollectionResumeBundle {
public:
    using Collector = std::function<Json(const Json&)>;
    using Progress = std::map<string, CatalogBundleProgress>;

    explicit CatalogCollectionResumeBundle(Collector collector = collect_catalog_snapshot_bundle);

    // Rebinding an identical identity preserves progress. A conflicting identity
    // throws and leaves the existing scope untouched.
    void bind(const CatalogBundleIdentity& identity);

    // Accept exactly the next page for this identity. Invalid identities, cursor
    // mismatches and duplicate pages throw before collection. Collection failures
    // are recorded per scope and can be retried with the same page cursor.
    void collect(const CatalogBundlePage& page);

    const CatalogBundleProgress& state(const string& key) const;
    const Progress& states() const noexcept { return progress_; }
    const CatalogResumeCursor& cursor() const noexcept { return cursor_; }
    Json checkpoint() const;
    static CatalogCollectionResumeBundle from_checkpoint(const Json&, Collector collector = collect_catalog_snapshot_bundle);

private:
    Collector collector_;
    CatalogResumeCursor cursor_;
    Progress progress_;
};

// Consume explicitly supplied pages and optional previous checkpoint.
Json collect_catalog_resume_bundle(const Json& request);

} // namespace cx::upstream_native
