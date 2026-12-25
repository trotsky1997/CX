// SPDX-License-Identifier: Apache-2.0
#include "catalog_aliases.hpp"
#include <set>
#include <stdexcept>
#include <tuple>

namespace cx::upstream_native {
namespace {
string required_text(const Json& value, const char* key) {
    if (!value.is_object() || !value.contains(key) || !value.at(key).is_string())
        throw std::invalid_argument(string("alias field must be text: ") + key);
    const string result = value.at(key).get<string>();
    if (result.empty()) throw std::invalid_argument(string("alias field is empty: ") + key);
    return result;
}

Json coordinate_json(const AliasCoordinate& c) {
    Json result{{"provider", c.provider}, {"registry", c.registry}, {"package", c.package}};
    if (c.version) result["version"] = *c.version;
    if (c.platform) result["platform"] = *c.platform;
    return result;
}

bool matches(const Json& record, const AliasCoordinate& c) {
    if (!record.is_object() || !record.contains("identity")) return false;
    const Json& i = record.at("identity");
    if (!i.is_object() || !i.contains("provider") || !i.contains("registry") || !i.contains("name")) return false;
    if (i.at("provider") != c.provider || i.at("registry") != c.registry || i.at("name") != c.package) return false;
    if (c.version && (!i.contains("version") || i.at("version") != *c.version)) return false;
    if (c.platform) {
        if (!i.contains("variant") || i.at("variant").is_null()) return false;
        const Json& v = i.at("variant");
        if (v.is_string()) { if (v != *c.platform) return false; }
        else if (!v.is_object() || (!v.contains("platform") && !v.contains("triplet")) ||
                 (v.contains("platform") && v.at("platform") != *c.platform) ||
                 (!v.contains("platform") && v.at("triplet") != *c.platform)) return false;
    }
    return true;
}
} // namespace

AliasDocument parse_catalog_aliases(std::string_view text, const Bounds& bounds) {
    if (text.size() > bounds.max_manifest_bytes) throw std::length_error("alias document exceeds byte bound");
    const Json root = Json::parse(text.begin(), text.end());
    if (!root.is_object() || !root.contains("format") || root.at("format") != "cx-catalog-aliases/1" ||
        !root.contains("aliases") || !root.at("aliases").is_array())
        throw std::invalid_argument("invalid cx-catalog-aliases/1 document");
    if (root.at("aliases").size() > bounds.max_records) throw std::length_error("alias count exceeds bound");
    AliasDocument result;
    std::set<string> names;
    std::size_t coordinate_count = 0;
    for (const auto& item : root.at("aliases")) {
        CatalogAlias alias;
        alias.name = required_text(item, "name");
        alias.scope = required_text(item, "scope");
        alias.provenance = required_text(item, "provenance");
        if (!names.insert(alias.name).second) throw std::invalid_argument("duplicate alias declaration: " + alias.name);
        if (!item.contains("coordinates") || !item.at("coordinates").is_array() || item.at("coordinates").empty())
            throw std::invalid_argument("alias must declare coordinates");
        std::set<std::tuple<string, string, string, std::optional<string>, std::optional<string>>> seen;
        for (const auto& value : item.at("coordinates")) {
            // An alias can name multiple native coordinates. Bound the total
            // coordinate inventory as well as the top-level alias count.
            if (coordinate_count >= bounds.max_records)
                throw std::length_error("alias coordinate count exceeds bound");
            ++coordinate_count;
            AliasCoordinate c{required_text(value, "provider"), required_text(value, "registry"),
                              required_text(value, "package"), std::nullopt, std::nullopt};
            if (value.contains("version")) c.version = required_text(value, "version");
            if (value.contains("platform")) c.platform = required_text(value, "platform");
            if (!seen.emplace(c.provider, c.registry, c.package, c.version, c.platform).second)
                throw std::invalid_argument("duplicate alias coordinate: " + alias.name);
            alias.coordinates.push_back(std::move(c));
        }
        result.aliases.push_back(std::move(alias));
    }
    return result;
}

Json describe_catalog_aliases(const AliasDocument& document) {
    Json aliases = Json::array();
    for (const auto& a : document.aliases) {
        Json coordinates = Json::array();
        for (const auto& c : a.coordinates) coordinates.push_back(coordinate_json(c));
        aliases.push_back({{"name", a.name}, {"scope", a.scope}, {"provenance", a.provenance},
                           {"coordinates", std::move(coordinates)}});
    }
    return {{"format", "cx-catalog-aliases/1"}, {"aliases", std::move(aliases)}};
}

AliasQueryResult query_catalog_alias(const AliasDocument& document, const string& name,
                                     const string& scope, const Json& original_records) {
    AliasQueryResult result;
    if (!original_records.is_array()) { result.error = AliasError::missing; return result; }
    const CatalogAlias* selected = nullptr;
    for (const auto& a : document.aliases) if (a.name == name) {
        if (selected) { result.error = AliasError::ambiguous; return result; }
        selected = &a;
    }
    if (!selected) { result.error = AliasError::missing; return result; }
    if (selected->scope != scope) { result.error = AliasError::scope_mismatch; return result; }
    for (const auto& record : original_records) {
        bool matched = false;
        for (const auto& coordinate : selected->coordinates) if (matches(record, coordinate)) { matched = true; break; }
        if (matched) result.originals.push_back(record);
    }
    if (result.originals.empty()) result.error = AliasError::missing;
    else if (result.originals.size() > 1) result.error = AliasError::ambiguous;
    return result;
}

string alias_error_name(AliasError error) {
    switch (error) {
    case AliasError::none: return "none";
    case AliasError::missing: return "missing";
    case AliasError::ambiguous: return "ambiguous";
    case AliasError::scope_mismatch: return "scope_mismatch";
    }
    return "missing";
}
} // namespace cx::upstream_native
