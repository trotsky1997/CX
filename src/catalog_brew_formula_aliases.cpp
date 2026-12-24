// SPDX-License-Identifier: Apache-2.0
#include "catalog_brew_formula_aliases.hpp"

#include <algorithm>
#include <set>
#include <tuple>

namespace cx::upstream_native {
namespace {

string brew_string_field(const Json& value, const char* key) {
    if (!value.is_object() || !value.contains(key) || !value.at(key).is_string())
        return {};
    return value.at(key).get<string>();
}

std::vector<string> brew_string_list(const Json& value, const char* key) {
    std::vector<string> result;
    if (!value.is_object() || !value.contains(key) || !value.at(key).is_array())
        return result;
    std::set<string> seen;
    for (const Json& item : value.at(key)) {
        if (!item.is_string()) continue;
        string name = item.get<string>();
        if (!name.empty() && seen.insert(name).second) result.push_back(name);
    }
    return result;
}

bool same_brew_coordinate(const AliasCoordinate& a, const AliasCoordinate& b) {
    return std::tie(a.provider, a.registry, a.package, a.version, a.platform) ==
           std::tie(b.provider, b.registry, b.package, b.version, b.platform);
}

} // namespace

BrewFormulaImport import_brew_formulas(const string& registry,
                                      const std::vector<BrewFormulaDocument>& documents) {
    BrewFormulaImport result;
    if (registry.empty()) {
        result.issues.push_back({{"code", "missing_registry"}});
        return result;
    }
    for (const BrewFormulaDocument& document : documents) {
        auto issue = [&](const char* code) {
            result.issues.push_back({{"source", document.source}, {"code", code}});
        };
        if (document.source.empty() || !document.formula.is_object()) {
            issue("invalid_document");
            continue;
        }
        const Json& formula = document.formula;
        const string name = brew_string_field(formula, "name");
        string package = brew_string_field(formula, "full_name");
        if (package.empty()) package = name;
        string version = brew_string_field(formula, "version");
        if (version.empty() && formula.contains("versions"))
            version = brew_string_field(formula.at("versions"), "stable");
        if (name.empty() || package.empty() || version.empty()) {
            issue("missing_identity");
            continue;
        }
        std::vector<HomebrewBottleVariant> variants = homebrew_bottle_variants(formula);
        if (variants.empty()) {
            issue("invalid_variants");
            continue;
        }
        AliasCoordinate coordinate{"homebrew", registry, package, version, std::nullopt};
        BrewFormulaEntry entry;
        entry.coordinate = coordinate;
        entry.source = document.source;
        entry.versioned_formulae = brew_string_list(formula, "versioned_formulae");
        entry.variants = std::move(variants);
        result.formulas.push_back(std::move(entry));
        for (const string& alias : brew_string_list(formula, "aliases")) {
            if (alias == name || alias == package) continue;
            CatalogAlias declaration;
            declaration.name = alias;
            declaration.scope = registry;
            declaration.provenance = document.source;
            declaration.coordinates.push_back(coordinate);
            result.aliases.aliases.push_back(std::move(declaration));
        }
    }
    return result;
}

BrewAliasResult resolve_brew_formula_alias(const BrewFormulaImport& imported,
                                          const string& registry, const string& alias) {
    BrewAliasResult result;
    bool other_scope = false;
    for (const CatalogAlias& declaration : imported.aliases.aliases) {
        if (declaration.name != alias) continue;
        if (declaration.scope != registry) {
            other_scope = true;
            continue;
        }
        for (const AliasCoordinate& coordinate : declaration.coordinates) {
            if (!result.coordinate) result.coordinate = coordinate;
            else if (!same_brew_coordinate(*result.coordinate, coordinate)) {
                result.coordinate.reset();
                result.error = AliasError::ambiguous;
                return result;
            }
        }
    }
    if (!result.coordinate)
        result.error = other_scope ? AliasError::scope_mismatch : AliasError::missing;
    return result;
}

} // namespace cx::upstream_native
