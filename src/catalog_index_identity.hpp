// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_catalog.hpp"
#include <array>

namespace cx::upstream_native {
inline constexpr const char* catalog_index_projection = "nested-identity/1";
using CatalogIndexIdentity = std::array<string, 4>;
inline string catalog_index_text(const Json& record, const char* key) {
    if (!record.contains(key) || record.at(key).is_null()) return {};
    if (!record.at(key).is_string())
        cx::fail("catalog.index.invalid_record", string("record field must be a string: ") + key);
    return record.at(key).get<string>();
}
inline CatalogIndexIdentity catalog_index_identity(const Json& record, bool legacy_columns=false) {
    const char* keys[] = {"provider","registry","name","version"};
    CatalogIndexIdentity result;
    if (!record.is_object()) cx::fail("catalog.index.invalid_record", "record must be an object");
    const auto nested = record.find("identity");
    if (nested != record.end() && !nested->is_object())
        cx::fail("catalog.index.invalid_record", "record identity must be an object");
    for (std::size_t i=0; i<result.size(); ++i) {
        const auto top = catalog_index_text(record,keys[i]);
        if (nested == record.end()) { result[i]=top; continue; }
        const auto canonical = catalog_index_text(*nested,keys[i]);
        // Empty legacy projection fields do not override actual nested
        // observations. Contradictory explicitly populated fields fail.
        if (!top.empty() && top != canonical)
            cx::fail("catalog.index.invalid_record", string("conflicting record identity field: ") + keys[i]);
        result[i] = legacy_columns ? top : canonical;
    }
    return result;
}
}
