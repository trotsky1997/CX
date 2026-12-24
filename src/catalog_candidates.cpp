// SPDX-License-Identifier: Apache-2.0
#include "catalog_flow.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace cx::upstream_native {
namespace {

struct AliasRule {
    string name;
    std::optional<string> provider;
    std::optional<string> registry;
    std::optional<string> version;
    string source_shape;
};

struct CandidateRequest {
    string name;
    std::optional<string> provider;
    std::optional<string> registry;
    std::optional<string> version;
    std::vector<AliasRule> aliases;
};

struct AliasMatch {
    bool matched = false;
    bool via_alias = false;
    string requested_name;
    string matched_name;
    string rule_source;
};

std::optional<string> read_optional_string(const Json& obj,
                                           const char* key,
                                           const string& context) {
    if (!obj.is_object() || !obj.contains(key) || obj.at(key).is_null()) {
        return std::nullopt;
    }
    if (!obj.at(key).is_string()) {
        fail("catalog_candidates_invalid_request",
             context + "." + key + " must be a string");
    }
    const string value = obj.at(key).get<string>();
    if (value.empty()) {
        return std::nullopt;
    }
    return value;
}

string first_non_empty_string(const Json& obj, const std::vector<const char*>& keys) {
    if (!obj.is_object()) {
        return {};
    }
    for (const char* key : keys) {
        if (obj.contains(key) && obj.at(key).is_string()) {
            const string val = obj.at(key).get<string>();
            if (!val.empty()) {
                return val;
            }
        }
    }
    return {};
}

std::optional<bool> read_bool_if_present(const Json& obj, const char* key) {
    if (!obj.is_object() || !obj.contains(key) || !obj.at(key).is_boolean()) {
        return std::nullopt;
    }
    return obj.at(key).get<bool>();
}

bool has_non_empty_value(const Json& obj, const char* key) {
    if (!obj.is_object() || !obj.contains(key)) {
        return false;
    }
    const Json& val = obj.at(key);
    if (val.is_null()) {
        return false;
    }
    if (val.is_string()) {
        return !val.get<string>().empty();
    }
    if (val.is_array() || val.is_object()) {
        return !val.empty();
    }
    return true;
}

void append_unique_json(Json& target_array, const Json& item) {
    if (!target_array.is_array() || item.is_null()) {
        return;
    }
    for (const auto& existing : target_array) {
        if (existing == item) {
            return;
        }
    }
    target_array.push_back(item);
}

void append_unique_string(Json& target_array, const string& value) {
    if (value.empty()) {
        return;
    }
    append_unique_json(target_array, Json(value));
}

void append_array_or_scalar(Json& target_array, const Json& value) {
    if (value.is_null()) {
        return;
    }
    if (value.is_array()) {
        for (const auto& entry : value) {
            append_unique_json(target_array, entry);
        }
        return;
    }
    if (value.is_object() && value.empty()) {
        return;
    }
    if (value.is_string() && value.get<string>().empty()) {
        return;
    }
    append_unique_json(target_array, value);
}

AliasRule parse_alias_object(const Json& obj,
                               const std::optional<string>& default_provider,
                               const std::optional<string>& default_registry,
                               const std::optional<string>& default_version,
                               const string& context) {
    if (!obj.is_object()) {
        fail("catalog_candidates_invalid_request", context + " must be an object");
    }
    if (!obj.contains("name") || !obj.at("name").is_string()) {
        fail("catalog_candidates_invalid_request",
             context + ".name must be a non-empty string");
    }
    AliasRule rule;
    rule.name = obj.at("name").get<string>();
    if (rule.name.empty()) {
        fail("catalog_candidates_invalid_request",
             context + ".name must be a non-empty string");
    }
    auto prov = read_optional_string(obj, "provider", context);
    auto reg = read_optional_string(obj, "registry", context);
    auto ver = read_optional_string(obj, "version", context);
    rule.provider = prov.has_value() ? prov : default_provider;
    rule.registry = reg.has_value() ? reg : default_registry;
    rule.version = ver.has_value() ? ver : default_version;
    rule.source_shape = "request.aliases";
    return rule;
}

CandidateRequest parse_request(const Json& request) {
    if (!request.is_object()) {
        fail("catalog_candidates_invalid_request", "request must be a JSON object");
    }
    if (!request.contains("name") || !request.at("name").is_string()) {
        fail("catalog_candidates_missing_name",
             "request.name is mandatory and must be a non-empty string");
    }
    CandidateRequest parsed;
    parsed.name = request.at("name").get<string>();
    if (parsed.name.empty()) {
        fail("catalog_candidates_missing_name",
             "request.name is mandatory and must be a non-empty string");
    }
    parsed.provider = read_optional_string(request, "provider", "request");
    parsed.registry = read_optional_string(request, "registry", "request");
    parsed.version = read_optional_string(request, "version", "request");

    if (!request.contains("aliases") || request.at("aliases").is_null()) {
        return parsed;
    }

    const Json& aliases_json = request.at("aliases");
    if (aliases_json.is_array()) {
        for (std::size_t idx = 0; idx < aliases_json.size(); ++idx) {
            const Json& entry = aliases_json.at(idx);
            const string ctx = "request.aliases[" + std::to_string(idx) + "]";
            if (entry.is_string()) {
                const string alias_name = entry.get<string>();
                if (alias_name.empty()) {
                    fail("catalog_candidates_invalid_request",
                         ctx + " must be a non-empty string");
                }
                parsed.aliases.push_back(AliasRule{
                    alias_name,
                    parsed.provider,
                    parsed.registry,
                    parsed.version,
                    "request.aliases",
                });
            } else if (entry.is_object()) {
                parsed.aliases.push_back(parse_alias_object(
                    entry, parsed.provider, parsed.registry, parsed.version, ctx));
            } else {
                fail("catalog_candidates_invalid_request",
                     ctx + " must be a string or object");
            }
        }
        return parsed;
    }

    if (aliases_json.is_object()) {
        for (auto it = aliases_json.begin(); it != aliases_json.end(); ++it) {
            const string key = it.key();
            if (key.empty()) {
                fail("catalog_candidates_invalid_request",
                     "request.aliases map keys must be non-empty");
            }
            const std::optional<string> scoped_provider =
                (key == "*") ? parsed.provider : std::optional<string>(key);
            const string ctx = "request.aliases." + key;
            const Json& val = it.value();
            if (val.is_string()) {
                const string alias_name = val.get<string>();
                if (alias_name.empty()) {
                    fail("catalog_candidates_invalid_request",
                         ctx + " must be a non-empty string");
                }
                parsed.aliases.push_back(AliasRule{
                    alias_name,
                    scoped_provider,
                    parsed.registry,
                    parsed.version,
                    "request.aliases",
                });
            } else if (val.is_object()) {
                parsed.aliases.push_back(parse_alias_object(
                    val, scoped_provider, parsed.registry, parsed.version, ctx));
            } else if (val.is_array()) {
                for (std::size_t idx = 0; idx < val.size(); ++idx) {
                    const Json& elem = val.at(idx);
                    const string elem_ctx = ctx + "[" + std::to_string(idx) + "]";
                    if (elem.is_string()) {
                        const string alias_name = elem.get<string>();
                        if (alias_name.empty()) {
                            fail("catalog_candidates_invalid_request",
                                 elem_ctx + " must be a non-empty string");
                        }
                        parsed.aliases.push_back(AliasRule{
                            alias_name,
                            scoped_provider,
                            parsed.registry,
                            parsed.version,
                            "request.aliases",
                        });
                    } else if (elem.is_object()) {
                        parsed.aliases.push_back(parse_alias_object(
                            elem, scoped_provider, parsed.registry, parsed.version, elem_ctx));
                    } else {
                        fail("catalog_candidates_invalid_request",
                             elem_ctx + " must be a string or object");
                    }
                }
            } else {
                fail("catalog_candidates_invalid_request",
                     ctx + " must be a string, array, or object");
            }
        }
        return parsed;
    }

    fail("catalog_candidates_invalid_request",
         "request.aliases must be an array or object");
}

bool exact_field_matches(const std::optional<string>& expected, const string& actual) {
    if (!expected.has_value()) {
        return true;
    }
    return *expected == actual;
}

AliasMatch match_record(const CandidateRequest& req,
                         const string& rec_name,
                         const string& rec_provider,
                         const string& rec_registry,
                         const string& rec_version) {
    if (rec_name.empty()) {
        return {};
    }
    if (rec_name == req.name &&
        exact_field_matches(req.provider, rec_provider) &&
        exact_field_matches(req.registry, rec_registry) &&
        exact_field_matches(req.version, rec_version)) {
        return AliasMatch{true, false, req.name, rec_name, "primary"};
    }
    for (const auto& rule : req.aliases) {
        if (rec_name == rule.name &&
            exact_field_matches(rule.provider, rec_provider) &&
            exact_field_matches(rule.registry, rec_registry) &&
            exact_field_matches(rule.version, rec_version)) {
            return AliasMatch{true, true, req.name, rec_name, rule.source_shape};
        }
    }
    return {};
}

Json extract_variants(const Json& rec, const Json& pkg) {
    Json variants = Json::array();
    if (rec.contains("variants")) {
        append_array_or_scalar(variants, rec.at("variants"));
    }
    if (rec.contains("variant")) {
        append_array_or_scalar(variants, rec.at("variant"));
    }
    if (pkg.is_object()) {
        if (pkg.contains("variants")) {
            append_array_or_scalar(variants, pkg.at("variants"));
        }
        if (pkg.contains("variant")) {
            append_array_or_scalar(variants, pkg.at("variant"));
        }
    }
    return variants;
}

Json extract_revisions(const Json& rec, const Json& pkg) {
    Json revisions = Json::array();
    if (rec.contains("revisions")) {
        append_array_or_scalar(revisions, rec.at("revisions"));
    }
    if (rec.contains("revision")) {
        append_array_or_scalar(revisions, rec.at("revision"));
    }
    if (pkg.is_object()) {
        if (pkg.contains("revisions")) {
            append_array_or_scalar(revisions, pkg.at("revisions"));
        }
        if (pkg.contains("revision")) {
            append_array_or_scalar(revisions, pkg.at("revision"));
        }
    }
    for (const char* extra_key : {"port_version", "epoch", "release"}) {
        if (rec.contains(extra_key) && !rec.at(extra_key).is_null()) {
            Json marker = Json::object();
            marker[extra_key] = rec.at(extra_key);
            append_unique_json(revisions, marker);
        }
    }
    return revisions;
}

Json extract_sources(const Json& rec, const Json& pkg, const Json& native_obj) {
    Json sources = Json::array();
    const auto collect_from = [&](const Json& container) {
        if (!container.is_object()) {
            return;
        }
        for (const char* key : {"sources", "source", "source_coordinates", "sourceCoordinates",
                                "old_source", "oldSource"}) {
            if (container.contains(key)) {
                append_array_or_scalar(sources, container.at(key));
            }
        }
    };
    collect_from(rec);
    collect_from(pkg);
    collect_from(native_obj);
    return sources;
}

Json extract_source_conditions(const Json& rec,
                                 const Json& pkg,
                                 const Json& sources,
                                 const Json& variants) {
    Json conditions = Json::array();
    const auto collect_condition_fields = [&](const Json& container) {
        if (!container.is_object()) {
            return;
        }
        for (const char* key : {"source_conditions", "sourceConditions", "conditions",
                                "condition", "constraints", "when"}) {
            if (container.contains(key)) {
                append_array_or_scalar(conditions, container.at(key));
            }
        }
        for (const char* env_key : {"platform", "platforms", "environment", "os", "arch", "target"}) {
            if (container.contains(env_key) && !container.at(env_key).is_null()) {
                const Json& val = container.at(env_key);
                if (!(val.is_string() && val.get<string>().empty()) &&
                    !(val.is_array() && val.empty()) &&
                    !(val.is_object() && val.empty())) {
                    Json cond = Json::object();
                    cond[env_key] = val;
                    append_unique_json(conditions, cond);
                }
            }
        }
    };

    collect_condition_fields(rec);
    collect_condition_fields(pkg);
    if (sources.is_array()) {
        for (const auto& src : sources) {
            collect_condition_fields(src);
        }
    }
    if (variants.is_array()) {
        for (const auto& var : variants) {
            collect_condition_fields(var);
        }
    }
    return conditions;
}

bool is_native_publish_record(const Json& rec,
                              const string& provider,
                              const Json& native_obj) {
    if (provider == "native" || provider == "cx" || provider == "cx-native" ||
        provider == "local-native") {
        return true;
    }
    if (read_bool_if_present(rec, "native_publish") == true ||
        read_bool_if_present(rec, "nativePublish") == true ||
        read_bool_if_present(rec, "is_native_publish") == true) {
        return true;
    }
    const string tag = first_non_empty_string(
        rec, {"kind", "role", "capability", "record_type", "origin", "format"});
    if (tag == "native-publish" || tag == "native_publish" || tag == "cx-publish" ||
        tag == "cx-native" || tag == "native" || tag == "publish" ||
        tag == "published" || tag == "cx-publish/1" || tag == "cx-native/1") {
        return true;
    }
    if (native_obj.is_object() &&
        (native_obj.contains("publish") ||
         read_bool_if_present(native_obj, "published") == true)) {
        return true;
    }
    return false;
}

Json extract_preserved_coordinates(const Json& rec,
                                     const Json& pkg,
                                     const Json& native_obj) {
    Json preserved = Json::object();
    Json locks = Json::array();
    const auto collect_locks = [&](const Json& container) {
        if (!container.is_object()) {
            return;
        }
        for (const char* key : {"lock", "lockfile", "lock_coordinates", "lockCoordinates",
                                "old_lock", "oldLock"}) {
            if (container.contains(key)) {
                append_array_or_scalar(locks, container.at(key));
            }
        }
    };
    collect_locks(rec);
    collect_locks(pkg);
    collect_locks(native_obj);
    if (!locks.empty()) {
        preserved["lock"] = (locks.size() == 1) ? locks.at(0) : locks;
        preserved["lockEntries"] = locks;
    }

    Json sources = extract_sources(rec, pkg, native_obj);
    if (!sources.empty()) {
        preserved["source"] = (sources.size() == 1) ? sources.at(0) : sources;
        preserved["sourceEntries"] = sources;
    }

    if (rec.contains("coordinate") && !rec.at("coordinate").is_null()) {
        preserved["coordinate"] = rec.at("coordinate");
    } else if (rec.contains("coordinates") && !rec.at("coordinates").is_null()) {
        preserved["coordinate"] = rec.at("coordinates");
    }
    if (native_obj.is_object() && !native_obj.empty()) {
        preserved["native"] = native_obj;
    }

    Json opaque_digests = Json::object();
    for (const char* key : {"digest", "digests", "integrity", "checksum", "checksums"}) {
        if (rec.contains(key) && !rec.at(key).is_null()) {
            opaque_digests[key] = rec.at(key);
        } else if (pkg.is_object() && pkg.contains(key) && !pkg.at(key).is_null()) {
            opaque_digests[key] = pkg.at(key);
        }
    }
    if (!opaque_digests.empty()) {
        preserved["opaqueDigests"] = opaque_digests;
    }
    return preserved;
}

bool coverage_marks_metadata_only(const Json& coverage, const string& provider) {
    if (!coverage.is_object()) {
        return false;
    }
    if (read_bool_if_present(coverage, "metadataOnly") == true ||
        read_bool_if_present(coverage, "metadata_only") == true) {
        return true;
    }
    if (!provider.empty() && coverage.contains("providers") &&
        coverage.at("providers").is_object() &&
        coverage.at("providers").contains(provider)) {
        const Json& entry = coverage.at("providers").at(provider);
        if (entry.is_object() &&
            (read_bool_if_present(entry, "metadataOnly") == true ||
             read_bool_if_present(entry, "metadata_only") == true ||
             read_bool_if_present(entry, "recipes") == false)) {
            return true;
        }
    }
    return false;
}

bool has_recipe_payload(const Json& rec, const Json& pkg, bool native_publish) {
    if (read_bool_if_present(rec, "missing_recipe") == true ||
        read_bool_if_present(rec, "missingRecipe") == true ||
        read_bool_if_present(rec, "recipe_missing") == true ||
        read_bool_if_present(rec, "recipeMissing") == true) {
        return false;
    }
    if (rec.contains("recipe")) {
        const Json& recipe = rec.at("recipe");
        if (recipe.is_null()) {
            return false;
        }
        if (recipe.is_object() && read_bool_if_present(recipe, "missing") == true) {
            return false;
        }
        if (has_non_empty_value(rec, "recipe")) {
            return true;
        }
    }
    for (const char* key : {"build_recipe", "buildRecipe", "recipe_path", "recipePath",
                            "artifacts"}) {
        if (has_non_empty_value(rec, key)) {
            return true;
        }
    }
    if (pkg.is_object()) {
        for (const char* key : {"recipe", "build_recipe", "buildRecipe", "artifacts", "build"}) {
            if (has_non_empty_value(pkg, key)) {
                return true;
            }
        }
    }
    if (native_publish) {
        for (const char* key : {"manifest", "archive", "payload", "artifact"}) {
            if (has_non_empty_value(rec, key)) {
                return true;
            }
        }
    }
    return false;
}

Json evaluate_source_ambiguity(const Json& rec, const Json& sources) {
    Json alternatives = Json::array();
    if (sources.is_array()) {
        for (const auto& src : sources) {
            append_unique_json(alternatives, src);
            if (src.is_object() && src.contains("alternatives") && src.at("alternatives").is_array()) {
                for (const auto& alt : src.at("alternatives")) {
                    append_unique_json(alternatives, alt);
                }
            }
        }
    }
    if (rec.contains("source_alternatives") && rec.at("source_alternatives").is_array()) {
        for (const auto& alt : rec.at("source_alternatives")) {
            append_unique_json(alternatives, alt);
        }
    }
    if (rec.contains("sourceAlternatives") && rec.at("sourceAlternatives").is_array()) {
        for (const auto& alt : rec.at("sourceAlternatives")) {
            append_unique_json(alternatives, alt);
        }
    }

    bool ambiguous = alternatives.size() > 1;
    if (read_bool_if_present(rec, "ambiguous_source") == true ||
        read_bool_if_present(rec, "source_ambiguous") == true ||
        read_bool_if_present(rec, "ambiguousSource") == true) {
        ambiguous = true;
    }
    if (sources.is_array() && sources.size() == 1 && sources.at(0).is_object() &&
        read_bool_if_present(sources.at(0), "ambiguous") == true) {
        ambiguous = true;
    }

    Json result = Json::object();
    result["ambiguous"] = ambiguous;
    result["reason"] = ambiguous ? "multiple-or-ambiguous-sources" : "single-or-none";
    result["alternatives"] = alternatives;
    return result;
}

Json build_cx_package_observation(const Json& rec,
                                  const Json& pkg,
                                  const string& id,
                                  const string& name,
                                  const string& version,
                                  const string& provider,
                                  const string& registry,
                                  const Json& variants,
                                  const Json& revisions,
                                  const Json& sources,
                                  const Json& source_conditions,
                                  const Json& preserved_coords) {
    Json obs = pkg.is_object() ? pkg : Json::object();
    obs["format"] = "cx-package/1";
    obs["schema"] = "cx-package/1";
    obs["id"] = id;
    obs["name"] = name;
    obs["version"] = version;
    obs["provider"] = provider;
    obs["registry"] = registry;
    obs["variants"] = variants;
    obs["revisions"] = revisions;
    obs["sources"] = sources;
    obs["sourceConditions"] = source_conditions;

    for (const char* passthrough : {"capability", "role", "kind", "dependencies",
                                    "features", "options", "triplets", "license",
                                    "description", "targets", "recipe"}) {
        if (!obs.contains(passthrough) && rec.contains(passthrough) &&
            !rec.at(passthrough).is_null()) {
            obs[passthrough] = rec.at(passthrough);
        }
    }
    if (preserved_coords.contains("lock")) {
        obs["lock"] = preserved_coords.at("lock");
    }
    if (preserved_coords.contains("opaqueDigests")) {
        obs["opaqueDigests"] = preserved_coords.at("opaqueDigests");
    }
    return obs;
}

} // namespace

Json catalog_candidates(const std::vector<Catalog>& catalogs, const Json& request) {
    const CandidateRequest req = parse_request(request);

    Json candidates = Json::array();
    Json native_publish_records = Json::array();
    Json ambiguity_alternatives = Json::array();
    Json distinct_providers = Json::array();
    Json distinct_versions = Json::array();
    bool any_source_ambiguous = false;

    for (std::size_t cat_idx = 0; cat_idx < catalogs.size(); ++cat_idx) {
        const Catalog& cat = catalogs[cat_idx];
        if (cat.records.is_null()) {
            continue;
        }
        if (!cat.records.is_array()) {
            fail("catalog_candidates_invalid_catalog",
                 "catalog[" + std::to_string(cat_idx) + "].records must be an array");
        }

        const string catalog_root = cat.root.empty() ? string() : u8(cat.root);
        const string catalog_id = [&]() {
            string cid = first_non_empty_string(cat.manifest, {"id", "catalog_id", "name"});
            return cid.empty() ? catalog_root : cid;
        }();
        const string catalog_snapshot =
            first_non_empty_string(cat.manifest, {"snapshot_id", "snapshot"});
        const string default_provider = first_non_empty_string(cat.manifest, {"provider"});
        const string default_registry = first_non_empty_string(cat.manifest, {"registry"});

        for (std::size_t rec_idx = 0; rec_idx < cat.records.size(); ++rec_idx) {
            const Json& rec = cat.records.at(rec_idx);
            if (!rec.is_object()) {
                fail("catalog_candidates_invalid_record",
                     "catalog[" + std::to_string(cat_idx) + "].records[" +
                         std::to_string(rec_idx) + "] must be an object");
            }

            const Json pkg = (rec.contains("package") && rec.at("package").is_object())
                                 ? rec.at("package")
                                 : Json::object();
            const Json coord = (rec.contains("coordinate") && rec.at("coordinate").is_object())
                                   ? rec.at("coordinate")
                                   : rec.value("identity", Json::object());
            const Json native_obj = (rec.contains("native") && rec.at("native").is_object())
                                        ? rec.at("native")
                                        : Json::object();

            string rec_name = first_non_empty_string(rec, {"name"});
            if (rec_name.empty()) {
                rec_name = first_non_empty_string(pkg, {"name"});
            }
            if (rec_name.empty()) {
                rec_name = first_non_empty_string(coord, {"name"});
            }

            string rec_provider = first_non_empty_string(rec, {"provider"});
            if (rec_provider.empty()) {
                rec_provider = first_non_empty_string(coord, {"provider"});
            }
            if (rec_provider.empty()) {
                rec_provider = first_non_empty_string(pkg, {"provider"});
            }
            if (rec_provider.empty()) {
                rec_provider = default_provider;
            }

            string rec_registry = first_non_empty_string(rec, {"registry"});
            if (rec_registry.empty()) {
                rec_registry = first_non_empty_string(coord, {"registry"});
            }
            if (rec_registry.empty()) {
                rec_registry = first_non_empty_string(pkg, {"registry"});
            }
            if (rec_registry.empty()) {
                rec_registry = default_registry;
            }

            string rec_version = first_non_empty_string(rec, {"version"});
            if (rec_version.empty()) {
                rec_version = first_non_empty_string(coord, {"version"});
            }
            if (rec_version.empty()) {
                rec_version = first_non_empty_string(pkg, {"version"});
            }

            const AliasMatch match =
                match_record(req, rec_name, rec_provider, rec_registry, rec_version);
            if (!match.matched) {
                continue;
            }

            string rec_id = first_non_empty_string(rec, {"id"});
            if (rec_id.empty()) {
                rec_id = first_non_empty_string(coord, {"id"});
            }
            if (rec_id.empty()) {
                rec_id = first_non_empty_string(pkg, {"id"});
            }
            if (rec_id.empty()) {
                rec_id = rec_provider + ":" + rec_registry + ":" + rec_name + "@" + rec_version;
            }

            string snapshot_id = first_non_empty_string(rec, {"snapshot_id", "snapshot"});
            if (snapshot_id.empty()) {
                snapshot_id = catalog_snapshot;
            }

            const Json variants = extract_variants(rec, pkg);
            const Json revisions = extract_revisions(rec, pkg);
            const Json sources = extract_sources(rec, pkg, native_obj);
            const Json source_conditions =
                extract_source_conditions(rec, pkg, sources, variants);
            const bool native_publish = is_native_publish_record(rec, rec_provider, native_obj);
            const Json preserved_coords = extract_preserved_coordinates(rec, pkg, native_obj);
            const Json source_ambiguity = evaluate_source_ambiguity(rec, sources);
            const bool src_ambiguous = source_ambiguity.at("ambiguous").get<bool>();
            if (src_ambiguous) {
                any_source_ambiguous = true;
            }

            const string kind_str = first_non_empty_string(rec, {"kind", "role", "capability"});
            const bool metadata_only =
                read_bool_if_present(rec, "metadata_only") == true ||
                read_bool_if_present(rec, "metadataOnly") == true ||
                kind_str == "metadata" || kind_str == "metadata-only" ||
                coverage_marks_metadata_only(cat.coverage, rec_provider) ||
                (rec.contains("provenance") && rec.at("provenance").is_object() &&
                 read_bool_if_present(rec.at("provenance"), "metadataOnly") == true);

            const bool recipe_present = has_recipe_payload(rec, pkg, native_publish);

            bool explicit_unproven = read_bool_if_present(rec, "unproven") == true ||
                                     read_bool_if_present(rec, "proven") == false ||
                                     read_bool_if_present(rec, "verified") == false ||
                                     read_bool_if_present(rec, "attested") == false;
            bool positive_proven = read_bool_if_present(rec, "proven") == true ||
                                   read_bool_if_present(rec, "verified") == true ||
                                   read_bool_if_present(rec, "attested") == true;
            if (rec.contains("provenance") && rec.at("provenance").is_object()) {
                const Json& prov = rec.at("provenance");
                if (read_bool_if_present(prov, "unproven") == true ||
                    read_bool_if_present(prov, "verified") == false ||
                    read_bool_if_present(prov, "proven") == false) {
                    explicit_unproven = true;
                }
                if (read_bool_if_present(prov, "verified") == true ||
                    read_bool_if_present(prov, "proven") == true) {
                    positive_proven = true;
                }
                const string pstatus = first_non_empty_string(prov, {"status"});
                if (pstatus == "unproven" || pstatus == "metadata-only" ||
                    pstatus == "missing-recipe") {
                    explicit_unproven = true;
                } else if (pstatus == "proven" || pstatus == "verified" ||
                           pstatus == "attested") {
                    positive_proven = true;
                }
            }
            if (native_publish && recipe_present &&
                (read_bool_if_present(rec, "published") == true ||
                 rec.contains("attestation") ||
                 rec.contains("native_publish") ||
                 rec.contains("nativePublish"))) {
                positive_proven = true;
            }
            const bool proven = !explicit_unproven && !metadata_only && positive_proven;

            const bool explicitly_disallowed =
                read_bool_if_present(rec, "consumptionAllowed") == false ||
                read_bool_if_present(rec, "consumption_allowed") == false ||
                read_bool_if_present(rec, "consumable") == false;

            Json reasons = Json::array();
            if (metadata_only) {
                append_unique_string(reasons, "metadata-only");
            }
            if (!proven) {
                append_unique_string(reasons, "unproven");
            }
            if (!recipe_present) {
                append_unique_string(reasons, "missing-recipe");
            }
            if (src_ambiguous) {
                append_unique_string(reasons, "ambiguous-source");
            }
            if (explicitly_disallowed) {
                append_unique_string(reasons, "explicitly-disallowed");
            }
            const bool consumption_allowed =
                !metadata_only && proven && recipe_present && !src_ambiguous &&
                !explicitly_disallowed;
            if (consumption_allowed) {
                append_unique_string(reasons, "proven-recipe-present");
            }

            const string provenance_status =
                metadata_only ? string("metadata-only")
                              : (!recipe_present ? string("missing-recipe")
                                                 : (src_ambiguous ? string("ambiguous-source")
                                                                  : (proven ? string("proven")
                                                                            : string("unproven"))));

            const Json observation = build_cx_package_observation(
                rec, pkg, rec_id, rec_name, rec_version, rec_provider, rec_registry,
                variants, revisions, sources, source_conditions, preserved_coords);

            Json adapter_coordinate = Json::object();
            adapter_coordinate["format"] = "cx-adapter-coordinate/1";
            adapter_coordinate["provider"] = rec_provider;
            adapter_coordinate["registry"] = rec_registry;
            adapter_coordinate["name"] = rec_name;
            adapter_coordinate["version"] = rec_version;
            adapter_coordinate["id"] = rec_id;
            adapter_coordinate["catalogId"] = catalog_id;
            adapter_coordinate["catalogRoot"] = catalog_root;
            adapter_coordinate["snapshotId"] = snapshot_id;
            adapter_coordinate["nativePublish"] = native_publish;
            adapter_coordinate["sourceCoordinates"] =
                preserved_coords.contains("source") ? preserved_coords.at("source") : Json(nullptr);
            adapter_coordinate["lockCoordinates"] =
                preserved_coords.contains("lock") ? preserved_coords.at("lock") : Json(nullptr);

            Json candidate = Json::object();
            candidate["format"] = "cx-package/1";
            candidate["observation"] = observation;
            candidate["adapterCoordinate"] = adapter_coordinate;
            candidate["consumptionAllowed"] = consumption_allowed;
            candidate["consumptionReason"] = reasons.empty() ? string("unknown")
                                                             : reasons.at(0).get<string>();
            candidate["provenance"] = Json::object({
                {"status", provenance_status},
                {"metadataOnly", metadata_only},
                {"recipePresent", recipe_present},
                {"proven", proven},
                {"reasons", reasons},
            });
            candidate["recordTag"] =
                native_publish ? "native-publish" : "catalog-metadata";
            candidate["nativePublish"] = native_publish;
            candidate["aliasDecision"] = Json::object({
                {"matchedBy", match.via_alias ? "alias" : "primary"},
                {"requestedName", match.requested_name},
                {"matchedName", match.matched_name},
                {"explicitAlias", match.via_alias},
                {"ruleSource", match.rule_source},
            });
            candidate["preservedCoordinates"] = preserved_coords;
            candidate["sourceAmbiguity"] = source_ambiguity;

            const std::size_t candidate_index = candidates.size();
            candidates.push_back(candidate);

            if (native_publish) {
                native_publish_records.push_back(candidate);
            }

            append_unique_string(distinct_providers, rec_provider);
            append_unique_string(distinct_versions, rec_version);

            ambiguity_alternatives.push_back(Json::object({
                {"candidateIndex", candidate_index},
                {"id", rec_id},
                {"provider", rec_provider},
                {"registry", rec_registry},
                {"name", rec_name},
                {"version", rec_version},
                {"recordTag", candidate.at("recordTag")},
                {"consumptionAllowed", consumption_allowed},
                {"adapterCoordinate", adapter_coordinate},
                {"variants", variants},
                {"revisions", revisions},
                {"sources", sources},
                {"sourceConditions", source_conditions},
                {"sourceAmbiguity", source_ambiguity},
            }));
        }
    }

    const bool overall_ambiguous = (candidates.size() > 1) || any_source_ambiguous;
    string ambiguity_reason = "none";
    if (candidates.empty()) {
        ambiguity_reason = "no-matching-candidates";
    } else if (candidates.size() > 1 && any_source_ambiguous) {
        ambiguity_reason = "multiple-candidates-and-ambiguous-sources";
    } else if (candidates.size() > 1) {
        ambiguity_reason = "multiple-candidates";
    } else if (any_source_ambiguous) {
        ambiguity_reason = "ambiguous-source";
    }

    Json normalized_aliases = Json::array();
    for (const auto& rule : req.aliases) {
        normalized_aliases.push_back(Json::object({
            {"name", rule.name},
            {"provider", rule.provider.has_value() ? Json(*rule.provider) : Json(nullptr)},
            {"registry", rule.registry.has_value() ? Json(*rule.registry) : Json(nullptr)},
            {"version", rule.version.has_value() ? Json(*rule.version) : Json(nullptr)},
        }));
    }

    Json result = Json::object();
    result["format"] = "cx-catalog-candidates/1";
    result["request"] = Json::object({
        {"name", req.name},
        {"provider", req.provider.has_value() ? Json(*req.provider) : Json(nullptr)},
        {"registry", req.registry.has_value() ? Json(*req.registry) : Json(nullptr)},
        {"version", req.version.has_value() ? Json(*req.version) : Json(nullptr)},
        {"aliases", normalized_aliases},
    });
    result["policy"] = Json::object({
        {"autoSelectLatestLexical", false},
        {"inferEquivalence", false},
        {"consumeMissingRecipes", false},
        {"fetchExecuted", false},
        {"packageBuildExecuted", false},
        {"aliasPolicy", "explicit-request-only"},
    });
    result["count"] = candidates.size();
    result["candidates"] = std::move(candidates);
    result["nativePublishRecords"] = std::move(native_publish_records);
    result["ambiguity"] = Json::object({
        {"ambiguous", overall_ambiguous},
        {"reason", ambiguity_reason},
        {"selected", nullptr},
        {"distinctProviders", std::move(distinct_providers)},
        {"distinctVersions", std::move(distinct_versions)},
        {"alternatives", std::move(ambiguity_alternatives)},
    });
    return result;
}

} // namespace cx::upstream_native
