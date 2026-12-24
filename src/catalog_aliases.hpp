// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_catalog.hpp"
#include <optional>
#include <string>
#include <vector>

namespace cx::upstream_native {

struct AliasCoordinate {
    string provider;
    string registry;
    string package;
    std::optional<string> version;
    std::optional<string> platform;
};

struct CatalogAlias {
    string name;
    string scope;
    string provenance;
    std::vector<AliasCoordinate> coordinates;
};

struct AliasDocument {
    std::vector<CatalogAlias> aliases;
};

enum class AliasError { none, missing, ambiguous, scope_mismatch };
struct AliasQueryResult {
    AliasError error = AliasError::none;
    std::vector<Json> originals;
};

// Parses a caller-supplied cx-catalog-aliases/1 JSON document within bounds.
AliasDocument parse_catalog_aliases(std::string_view text, const Bounds& = {});
Json describe_catalog_aliases(const AliasDocument&);
AliasQueryResult query_catalog_alias(const AliasDocument&, const string& name,
                                     const string& scope, const Json& original_records);
string alias_error_name(AliasError);

} // namespace cx::upstream_native
