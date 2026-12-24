// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "catalog_aliases.hpp"
#include "catalog_homebrew_bottle_variants.hpp"

#include <vector>

namespace cx::upstream_native {

// One explicitly supplied local formula document. source identifies the local
// snapshot entry and is retained as evidence. No files or URLs are opened.
struct BrewFormulaDocument {
    string source;
    Json formula;
};

struct BrewFormulaEntry {
    AliasCoordinate coordinate;
    string source;
    std::vector<string> versioned_formulae;
    std::vector<HomebrewBottleVariant> variants;
};

struct BrewFormulaImport {
    std::vector<BrewFormulaEntry> formulas;
    AliasDocument aliases;
    Json issues = Json::array();
};

// registry is the caller's canonical upstream registry coordinate. Formula
// full_name is used as the package coordinate when present, otherwise name.
// Only aliases explicitly declared by imported formulas are emitted.
BrewFormulaImport import_brew_formulas(const string& registry,
                                      const std::vector<BrewFormulaDocument>& documents);

struct BrewAliasResult {
    AliasError error = AliasError::none;
    std::optional<AliasCoordinate> coordinate;
};

// Resolve an exact alias in one registry. Multiple distinct declared targets
// are ambiguous and never yield a coordinate.
BrewAliasResult resolve_brew_formula_alias(const BrewFormulaImport& imported,
                                          const string& registry, const string& alias);

// Caller integration: pass the registry's existing canonical coordinate and
// its explicitly loaded formula JSON documents to import_brew_formulas.
// Use formulas[].coordinate for identity and variants[].dependencies for the
// effective platform dependencies. Register aliases only after successful
// resolution with resolve_brew_formula_alias. Versioned formula names are
// references to separate formula documents and must never be registered as
// aliases. Link catalog_homebrew_bottle_variants.cpp with this implementation.

} // namespace cx::upstream_native
