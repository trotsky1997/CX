// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"
#include "catalog_homebrew_bottle_variants.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace cx::upstream_native {
namespace {

bool has(const Json& value, const char* key) {
    return value.is_object() && value.contains(key) && !value.at(key).is_null();
}

string as_string(const Json& value) {
    return value.is_string() ? value.get<string>() : string{};
}

string field(const Json& value, const char* key) {
    return has(value, key) ? as_string(value.at(key)) : string{};
}

Json array_or_empty(const Json& value, const char* key) {
    return has(value, key) && value.at(key).is_array() ? value.at(key) : Json::array();
}

string safe_id(string value) {
    for (char& c : value) {
        const auto u = static_cast<unsigned char>(c);
        if (!std::isalnum(u) && c != '-' && c != '_' && c != '.' && c != '@') c = '_';
    }
    return value;
}

// Encode the complete platform tag so distinct native tags cannot collide
// through punctuation replacement in generated variation identities.
string platform_id(const string& platform) {
    static constexpr char hex[] = "0123456789abcdef";
    string result;
    for (unsigned char c : platform) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '@') result += static_cast<char>(c);
        else {
            result += '%';
            result += hex[c >> 4];
            result += hex[c & 15];
        }
    }
    return result;
}

Json dependencies_for(const Json& formula) {
    Json result = Json::array();
    const char* groups[] = {"dependencies", "build_dependencies", "recommended_dependencies",
                            "optional_dependencies", "test_dependencies", "uses_from_macos"};
    for (const char* group : groups) {
        const Json values = array_or_empty(formula, group);
        for (const auto& item : values) {
            string name;
            string requirement;
            if (item.is_string()) name = item.get<string>();
            else if (item.is_object()) {
                name = field(item, "name");
                requirement = field(item, "version");
            }
            if (name.empty()) continue;
            result.push_back(Json{{"name", name}, {"requirement", requirement}, {"role", group}});
        }
    }
    return result;
}

Json cask_dependencies(const Json& cask) {
    Json deps = Json::array();
    if (has(cask, "depends_on") && cask.at("depends_on").is_object()) {
        const Json& dependencies = cask.at("depends_on");
        for (auto it = dependencies.begin(); it != dependencies.end(); ++it)
            deps.push_back(Json{{"name", it.key()}, {"requirement", it.value()}, {"role", "cask"}});
    }
    return deps;
}

// Homebrew variation objects contain only the fields that differ from the
// base entry. Replace supplied fields as a whole, including empty arrays and
// dependency objects, so an explicit removal does not inherit stale entries.
Json effective_entry(const Json& base, const Json& variation) {
    Json effective = base;
    effective.erase("variations");
    for (auto it = variation.begin(); it != variation.end(); ++it) {
        if (!it.value().is_null()) effective[it.key()] = it.value();
    }
    return effective;
}

void collect_formula(CollectionBuilder& builder, const Json& formula, const string& path) {
    if (!formula.is_object()) {
        builder.issue(path, "invalid_formula", "Formula entry is not a JSON object");
        return;
    }
    const string name = field(formula, "name").empty() ? field(formula, "full_name") : field(formula, "name");
    Json base = formula;
    base.erase("variations");
    const auto native_variants = homebrew_bottle_variants(base);
    if (name.empty() || native_variants.empty()) {
        builder.issue(path, "missing_formula_identity", "Formula entry has no name or current version");
        return;
    }

    const Json deps = dependencies_for(formula);
    Json metadata = Json::object();
    for (const char* key : {"full_name", "tap", "desc", "homepage", "license", "urls",
                            "versions", "oldnames", "aliases", "ruby_source_path", "source"})
        if (has(formula, key)) metadata[key] = formula.at(key);
    metadata["provider"] = "homebrew";
    metadata["sourcePath"] = path;
    metadata["currentSnapshotOnly"] = true;

    Json bottles = Json::object();
    if (has(formula, "bottle") && formula.at("bottle").is_object()) {
        const Json& bottle = formula.at("bottle");
        if (has(bottle, "stable") && bottle.at("stable").is_object()) {
            const Json& stable = bottle.at("stable");
            if (has(stable, "files") && stable.at("files").is_object()) bottles = stable.at("files");
        }
    }

    const Json aliases = array_or_empty(formula, "aliases");
    auto emit = [&](const string& record_name, const string& native_suffix,
                    const string& alias_of, const HomebrewBottleVariant& native) {
        Json variant = Json{{"kind", "formula"}, {"bottleTag", native.platform}, {"bottleRebuild", native.rebuild}};
        const Json bottle = bottles.contains(native.platform) ? bottles.at(native.platform) : Json{};
        if (!bottle.is_null()) variant["bottle"] = bottle;
        Json record_metadata = metadata;
        if (!alias_of.empty()) record_metadata["aliasOf"] = alias_of;
        if (has(formula, "variations") && formula.at("variations").is_object() && formula.at("variations").contains(native.platform))
            record_metadata["platformVariation"] = formula.at("variations").at(native.platform);
        builder.add(record_name, native.version, "formula:" + safe_id(name) + native_suffix,
                    native.revision, variant, native.dependencies.is_array() ? native.dependencies : deps, record_metadata, path);
    };

    for (const auto& native : native_variants)
        emit(name, native.platform.empty() ? string{} : "#" + safe_id(native.platform), "", native);

    for (const auto& alias_value : aliases) {
        if (!alias_value.is_string()) continue;
        const string alias = alias_value.get<string>();
        if (alias.empty() || alias == name) continue;
        for (const auto& native : native_variants)
            emit(alias, "#alias:" + safe_id(alias) + (native.platform.empty() ? string{} : ":" + safe_id(native.platform)), name, native);
    }

    // Keep the existing bottle records and expand the API's platform
    // overrides independently. Each platform has a stable identity even if
    // the order of the JSON members or the available bottles changes.
    if (!has(formula, "variations") || !formula.at("variations").is_object()) return;
    const Json& variations = formula.at("variations");
    for (auto it = variations.begin(); it != variations.end(); ++it) {
        const string platform = it.key();
        if (platform.empty() || !it.value().is_object()) continue;
        const Json effective = effective_entry(formula, it.value());
        string version = field(effective, "version");
        if (version.empty() && has(effective, "versions") && effective.at("versions").is_object())
            version = field(effective.at("versions"), "stable");
        if (version.empty()) version = native_variants.front().version;
        const Json revision = has(effective, "revision") ? effective.at("revision") : native_variants.front().revision;
        const Json variation_deps = dependencies_for(effective);
        Json variant{{"kind", "formula"}, {"platform", platform}};
        if (bottles.contains(platform)) variant["bottle"] = bottles.at(platform);
        Json record_metadata = metadata;
        record_metadata["platformVariation"] = it.value();
        const string suffix = "#variation:" + platform_id(platform);
        builder.add(name, version, "formula:" + safe_id(name) + suffix, revision,
                    variant, variation_deps, record_metadata, path);
        for (const auto& alias_value : aliases) {
            if (!alias_value.is_string()) continue;
            const string alias = alias_value.get<string>();
            if (alias.empty() || alias == name) continue;
            Json alias_metadata = record_metadata;
            alias_metadata["aliasOf"] = name;
            builder.add(alias, version, "formula:" + safe_id(name) + "#alias:" + safe_id(alias) + ":variation:" + platform_id(platform),
                        revision, variant, variation_deps, alias_metadata, path);
        }
    }
}

void collect_cask(CollectionBuilder& builder, const Json& entry, const string& path) {
    if (!entry.is_object()) {
        builder.issue(path, "invalid_cask", "Cask entry is not a JSON object");
        return;
    }
    const string name = field(entry, "token").empty() ? field(entry, "name") : field(entry, "token");
    const string version = field(entry, "version");
    if (name.empty() || version.empty()) {
        builder.issue(path, "missing_cask_identity", "Cask entry has no token or current version");
        return;
    }
    auto emit = [&](const Json& effective, const string& native_id, const string& platform, const Json& variation) {
        Json metadata = effective;
        metadata.erase("variations");
        metadata["provider"] = "homebrew-cask";
        metadata["sourcePath"] = path;
        metadata["currentSnapshotOnly"] = true;
        Json variant{{"kind", "cask"}};
        if (!platform.empty()) {
            variant["platform"] = platform;
            metadata["platformVariation"] = variation;
        }
        for (const char* key : {"url", "sha256", "arch", "container", "auto_updates"})
            if (has(effective, key)) variant[key] = effective.at(key);
        const Json revision = has(effective, "revision") ? effective.at("revision") : Json(0);
        const string effective_version = field(effective, "version");
        builder.add(name, effective_version.empty() ? version : effective_version, native_id,
                    revision, variant, cask_dependencies(effective), metadata, path);
    };
    const string native_id = "cask:" + safe_id(name);
    emit(entry, native_id, "", Json{});
    if (!has(entry, "variations") || !entry.at("variations").is_object()) return;
    const Json& variations = entry.at("variations");
    for (auto it = variations.begin(); it != variations.end(); ++it) {
        if (it.key().empty() || !it.value().is_object()) continue;
        emit(effective_entry(entry, it.value()), native_id + "#variation:" + platform_id(it.key()),
             it.key(), it.value());
    }
}

void consume_document(CollectionBuilder& builder, const string& path, bool cask) {
    Json document = builder.json_document(path);
    if (document.is_discarded() || document.is_null()) return;
    auto consume_one = [&](const Json& entry, const string& entry_path) {
        if (cask) collect_cask(builder, entry, entry_path);
        else collect_formula(builder, entry, entry_path);
    };
    if (document.is_array()) {
        for (std::size_t i = 0; i < document.size(); ++i)
            consume_one(document[i], path + "[" + std::to_string(i) + "]");
    } else if (document.is_object()) consume_one(document, path);
    else builder.issue(path, "invalid_document_shape", "Expected a JSON object or array");
}

} // namespace

CollectionResult collect_homebrew(const CollectionInput& input, const Bounds& bounds) {
    CollectionBuilder builder(input, "homebrew", bounds);
    bool found = false;
    for (const auto& item : input.documents) {
        const string& path = item.first;
        if (path == "formula.json" || path == "api/formula.json" ||
            path.rfind("formula/", 0) == 0 || path.rfind("api/formula/", 0) == 0) {
            consume_document(builder, path, false);
            found = true;
        } else if (path == "cask.json" || path == "api/cask.json" ||
                   path.rfind("cask/", 0) == 0 || path.rfind("api/cask/", 0) == 0) {
            consume_document(builder, path, true);
            found = true;
        }
    }
    if (!found) builder.issue("", "no_homebrew_documents",
                              "Supply formula.json, formula objects, or optional cask JSON");
    return builder.finish("homebrew-current-snapshot", false);
}

} // namespace cx::upstream_native
