// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "catalog_suggestions.hpp"

#include <string>
#include <vector>

namespace cx::upstream_native {

// Identity is scoped to a provider and registry. A name is a search key,
// whereas a native ID identifies a package within that scope.
struct CatalogDependencyCandidate {
    CatalogSuggestionRecord record;
    std::string version;
};

enum class DependencyKeyKind { native_id, name };

struct CatalogDependencyRule {
    std::string provider;
    std::string registry;
    std::string key;
    DependencyKeyKind key_kind = DependencyKeyKind::native_id;
    std::string version_expression = "*";
};

enum class DependencyChoiceStatus { available, missing, ambiguous, invalid_rule };

struct CatalogDependencyChoice {
    CatalogDependencyCandidate candidate;
    std::string label;
};

struct CatalogDependencyChoices {
    DependencyChoiceStatus status = DependencyChoiceStatus::missing;
    std::string explanation;
    std::vector<CatalogDependencyChoice> choices;
};

// Resolve within the exact provider and registry. Names and IDs are matched
// verbatim. A name matching multiple native IDs is ambiguous, even when only
// one of those IDs has a matching version.
//
// Expressions are *, an exact version, =version, or comma-separated numeric
// comparisons using <, <=, >, >= and =. Numeric versions consist of decimal
// components separated by dots. Exact comparisons retain the original text.
// Ordered comparisons zero-pad missing components and reject nonnumeric
// candidate versions. Whitespace around clauses and operators is ignored.
// Results are sorted by native ID and then version text. Duplicate identity
// and version pairs are collapsed, with the lexically first name retained.
CatalogDependencyChoices catalog_dependency_choices(
    const std::vector<CatalogDependencyCandidate>& candidates,
    const CatalogDependencyRule& rule);

// Stable, provider-qualified label. Reserved bytes are percent-encoded.
std::string catalog_dependency_choice_label(const CatalogDependencyCandidate& candidate);

} // namespace cx::upstream_native
