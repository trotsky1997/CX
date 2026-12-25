// SPDX-License-Identifier: Apache-2.0
#include "catalog_homebrew_bottle_variants.hpp"

#include <set>

namespace cx::upstream_native {
namespace {

const Json* object_field(const Json& value, const char* key) {
    if (!value.is_object() || !value.contains(key)) return nullptr;
    const Json& field = value.at(key);
    return field.is_object() ? &field : nullptr;
}

string string_field(const Json& value, const char* key) {
    if (!value.is_object() || !value.contains(key) || !value.at(key).is_string())
        return {};
    return value.at(key).get<string>();
}

Json number_or_zero(const Json& value, const char* key) {
    if (value.is_object() && value.contains(key) && value.at(key).is_number_integer())
        return value.at(key);
    return Json(0);
}

} // namespace

Json homebrew_formula_dependencies(const Json& formula) {
    Json result = Json::array();
    const char* groups[] = {"dependencies", "build_dependencies", "recommended_dependencies",
                            "optional_dependencies", "test_dependencies", "uses_from_macos"};
    for (const char* group : groups) {
        if (!formula.contains(group) || !formula.at(group).is_array()) continue;
        const Json& entries = formula.at(group);
        const Json* bounds = nullptr;
        if (string(group) == "uses_from_macos" && formula.contains("uses_from_macos_bounds") &&
            formula.at("uses_from_macos_bounds").is_array())
            bounds = &formula.at("uses_from_macos_bounds");
        for (std::size_t i = 0; i < entries.size(); ++i) {
            const Json& entry = entries[i];
            string name;
            Json requirement = "";
            if (entry.is_string()) name = entry.get<string>();
            else if (entry.is_object()) {
                name = string_field(entry, "name");
                if (!name.empty()) {
                    if (entry.contains("version")) requirement = entry.at("version");
                    else if (entry.contains("requirement")) requirement = entry.at("requirement");
                } else if (entry.size() == 1) {
                    // Homebrew also represents dependency names as object keys.
                    name = entry.begin().key();
                    requirement = entry.begin().value();
                }
            }
            if (name.empty()) continue;
            Json dependency = {{"name", name}, {"requirement", requirement}, {"role", group}};
            if (bounds && i < bounds->size()) dependency["bounds"] = (*bounds)[i];
            result.push_back(dependency);
        }
    }
    return result;
}

std::vector<HomebrewBottleVariant> homebrew_bottle_variants(const Json& formula) {
    std::vector<HomebrewBottleVariant> result;
    if (!formula.is_object()) return result;
    string name = string_field(formula, "name");
    if (name.empty()) name = string_field(formula, "full_name");
    string version = string_field(formula, "version");
    if (version.empty()) {
        if (const Json* versions = object_field(formula, "versions"))
            version = string_field(*versions, "stable");
    }
    if (name.empty() || version.empty()) return result;

    const Json* bottle = object_field(formula, "bottle");
    const Json* stable = bottle ? object_field(*bottle, "stable") : nullptr;
    const Json* files = stable ? object_field(*stable, "files") : nullptr;
    const Json* variations = object_field(formula, "variations");
    const Json revision = number_or_zero(formula, "revision");
    const Json rebuild = stable ? number_or_zero(*stable, "rebuild") : Json(0);

    std::set<string> platforms;
    if (files) {
        for (auto it = files->begin(); it != files->end(); ++it)
            if (!it.key().empty()) platforms.insert(it.key());
    }
    if (variations) {
        for (auto it = variations->begin(); it != variations->end(); ++it)
            if (!it.key().empty() && it.value().is_object()) platforms.insert(it.key());
    }
    if (platforms.empty()) platforms.insert("");

    for (const string& platform : platforms) {
        Json effective = formula;
        if (variations && !platform.empty() && variations->contains(platform)) {
            const Json& variation = variations->at(platform);
            if (variation.is_object()) {
                // Homebrew variation fields replace the corresponding base fields.
                for (auto it = variation.begin(); it != variation.end(); ++it)
                    effective[it.key()] = it.value();
                if (variation.contains("uses_from_macos") && !variation.contains("uses_from_macos_bounds"))
                    effective.erase("uses_from_macos_bounds");
            }
        }
        HomebrewBottleVariant variant;
        variant.name = name;
        variant.version = version;
        variant.platform = platform;
        variant.revision = revision;
        variant.rebuild = rebuild;
        variant.dependencies = homebrew_formula_dependencies(effective);
        result.push_back(variant);
    }
    return result;
}

} // namespace cx::upstream_native
