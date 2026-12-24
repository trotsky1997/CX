// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "catalog_page.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace cx::upstream_native {

// The native identity is retained verbatim. Display names are not identities.
struct CatalogSuggestionRecord {
    std::string provider;
    std::string registry;
    std::string native_id;
    std::string name;
};

struct CatalogSuggestion {
    CatalogSuggestionRecord record;
    std::string label;
};

inline constexpr std::size_t catalog_suggestions_max_limit = catalog_page_max_limit;

// In-memory index over normalized records. Construction copies the supplied
// records, so subsequent changes to the source do not affect the index.
class CatalogSuggestions {
  public:
    explicit CatalogSuggestions(const std::vector<CatalogSuggestionRecord>& records);

    // Import an array of normalized objects containing provider, registry,
    // native_id and name strings. Missing or non-string fields are rejected.
    static CatalogSuggestions from_records(const Json& records);

    // Search name and native ID, ignoring ASCII case. A zero limit returns no
    // results. Limits above catalog_suggestions_max_limit are clamped.
    std::vector<CatalogSuggestion> search(const std::string& query,
                                          std::size_t limit) const;

    // Complete the beginning of a name or native ID with the same bounds.
    std::vector<CatalogSuggestion> complete(const std::string& prefix,
                                            std::size_t limit) const;

    std::size_t size() const noexcept;

  private:
    struct Entry {
        CatalogSuggestion suggestion;
        std::string folded_name;
        std::string folded_id;
        std::string folded_provider;
        std::string folded_registry;
    };
    std::vector<Entry> entries_;
    std::vector<CatalogSuggestion> find(const std::string& query,
                                        std::size_t limit, bool prefix) const;
};

} // namespace cx::upstream_native
