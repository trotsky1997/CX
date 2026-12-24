// SPDX-License-Identifier: Apache-2.0
#include "native_catalog_extensions.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <initializer_list>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::upstream_native {
namespace {

[[noreturn]] void throw_query_error(const std::string &code, const std::string &message) {
    cx::fail(code, message);
}

std::string json_string(const Json &obj, const char *key) {
    if (!obj.is_object()) {
        return {};
    }
    const auto it = obj.find(key);
    if (it != obj.end() && it->is_string()) {
        return it->get<std::string>();
    }
    return {};
}

std::string first_non_empty_string(const Json &obj, std::initializer_list<const char *> keys) {
    if (!obj.is_object()) {
        return {};
    }
    for (const char *key : keys) {
        std::string value = json_string(obj, key);
        if (!value.empty()) {
            return value;
        }
    }
    return {};
}

std::string trim_copy(std::string_view sv) {
    std::size_t begin = 0;
    while (begin < sv.size() && std::isspace(static_cast<unsigned char>(sv[begin])) != 0) {
        ++begin;
    }
    std::size_t end = sv.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(sv[end - 1])) != 0) {
        --end;
    }
    return std::string(sv.substr(begin, end - begin));
}

bool starts_with(std::string_view value, std::string_view prefix) {
    return value.size() >= prefix.size() && value.substr(0, prefix.size()) == prefix;
}

void validate_catalog_manifests(const std::vector<Catalog> &catalogs) {
    for (const Catalog &catalog : catalogs) {
        if (!catalog.manifest.is_object()) {
            continue;
        }
        const std::string fmt = json_string(catalog.manifest, "format");
        if (!fmt.empty() && fmt != "cx-upstream-catalog/1") {
            throw_query_error("invalid_catalog_format",
                              "unsupported catalog manifest format: " + fmt);
        }
    }
}

struct RecordView {
    std::string id;
    std::string provider;
    std::string registry;
    std::string name;
    std::string version;
    Json identity = Json::object();
    const Json *capability = nullptr;
    const Json *source_ids = nullptr;
    const Json *package = nullptr;
    std::string record_sha256;
};

RecordView inspect_record(const Json &record) {
    RecordView view;
    if (!record.is_object()) {
        return view;
    }
    view.id = json_string(record, "id");
    view.record_sha256 = json_string(record, "recordSha256");

    if (const auto it = record.find("sourceIds"); it != record.end() && it->is_array()) {
        view.source_ids = &(*it);
    }
    if (const auto it = record.find("capability"); it != record.end() && !it->is_null()) {
        view.capability = &(*it);
    }
    if (const auto it = record.find("package"); it != record.end() && it->is_object()) {
        view.package = &(*it);
    }

    if (const auto it = record.find("identity"); it != record.end() && it->is_object()) {
        view.identity = *it;
    }

    view.provider = json_string(view.identity, "provider");
    view.registry = json_string(view.identity, "registry");
    view.name = json_string(view.identity, "name");
    view.version = json_string(view.identity, "version");

    if (view.package != nullptr) {
        if (view.provider.empty()) {
            view.provider = json_string(*view.package, "provider");
        }
        if (view.registry.empty()) {
            view.registry = json_string(*view.package, "registry");
        }
        if (view.name.empty()) {
            view.name = json_string(*view.package, "name");
        }
        if (view.version.empty()) {
            view.version = json_string(*view.package, "version");
        }
    }
    return view;
}

bool record_matches_common_filters(const RecordView &rec, const Query &query) {
    if (!query.id.empty() && rec.id != query.id) {
        return false;
    }
    if (!query.version.empty() && rec.version != query.version) {
        return false;
    }
    return true;
}

Json serialize_query_echo(const Query &query, std::string_view operation) {
    return Json{
        {"operation", std::string(operation)},
        {"text", query.text},
        {"name", query.name},
        {"provider", query.provider},
        {"registry", query.registry},
        {"version", query.version},
        {"id", query.id},
        {"role", query.role},
        {"limit", query.limit},
        {"includePackage", query.include_package},
    };
}

void collect_sources_and_coverage(const std::vector<Catalog> &catalogs,
                                  Json &out_sources,
                                  Json &out_snapshots,
                                  Json &out_coverage) {
    out_sources = Json::array();
    out_snapshots = Json::array();
    Json catalog_cov = Json::array();

    for (std::size_t idx = 0; idx < catalogs.size(); ++idx) {
        const Catalog &catalog = catalogs[idx];
        const std::string root_str = u8(catalog.root);
        const std::string snapshot_id = json_string(catalog.manifest, "snapshotId");

        Json cov = Json::object();
        if (!catalog.coverage.is_null() && (!catalog.coverage.is_object() || !catalog.coverage.empty())) {
            cov = catalog.coverage;
        } else if (catalog.manifest.is_object()) {
            const auto it = catalog.manifest.find("coverage");
            if (it != catalog.manifest.end() && !it->is_null()) {
                cov = *it;
            }
        }

        out_snapshots.push_back(Json{
            {"catalogIndex", idx},
            {"root", root_str},
            {"snapshotId", snapshot_id},
            {"coverage", cov},
        });

        catalog_cov.push_back(Json{
            {"catalogIndex", idx},
            {"root", root_str},
            {"snapshotId", snapshot_id},
            {"coverage", cov},
        });

        if (!catalog.manifest.is_object()) {
            continue;
        }
        const auto sources_it = catalog.manifest.find("sources");
        if (sources_it == catalog.manifest.end() || !sources_it->is_array()) {
            continue;
        }
        for (const Json &src : *sources_it) {
            if (!src.is_object()) {
                continue;
            }
            Json entry = src;
            entry["catalogIndex"] = idx;
            entry["catalogRoot"] = root_str;
            if (!snapshot_id.empty() && !entry.contains("catalogSnapshotId")) {
                entry["catalogSnapshotId"] = snapshot_id;
            }
            out_sources.push_back(std::move(entry));
        }
    }

    out_coverage = Json{
        {"catalogs", std::move(catalog_cov)},
    };
}

Json build_result_base(std::size_t catalog_index, const RecordView &rec, const Query &query) {
    Json item = Json::object();
    item["catalogIndex"] = catalog_index;
    if (!rec.id.empty()) {
        item["id"] = rec.id;
    }
    if (rec.source_ids != nullptr) {
        item["sourceIds"] = *rec.source_ids;
    }
    item["identity"] = rec.identity;
    if (rec.capability != nullptr) {
        item["capability"] = *rec.capability;
    }
    if (!rec.record_sha256.empty()) {
        item["recordSha256"] = rec.record_sha256;
    }
    if (query.include_package && rec.package != nullptr) {
        item["package"] = *rec.package;
    }
    return item;
}

Json make_response(const std::vector<Catalog> &catalogs,
                   const Query &query,
                   std::string_view operation,
                   const Json &results,
                   std::size_t total) {
    Json sources;
    Json snapshots;
    Json coverage;
    collect_sources_and_coverage(catalogs, sources, snapshots, coverage);

    return Json{
        {"format", "cx-native-catalog-query/1"},
        {"operation", std::string(operation)},
        {"consumption", false},
        {"query", serialize_query_echo(query, operation)},
        {"limit", query.limit},
        {"total", total},
        {"returned", results.size()},
        {"truncated", total > results.size()},
        {"catalogCount", catalogs.size()},
        {"sources", std::move(sources)},
        {"snapshots", std::move(snapshots)},
        {"coverage", std::move(coverage)},
        {"results", results},
    };
}

struct DependencyObs {
    std::string name;
    std::string provider;
    std::string registry;
    std::string version_expression;
    Json condition;
    bool has_condition = false;
    std::string role;
    bool unresolved = true;
    Json raw;
};

bool resolve_unresolved_flag(const Json &dep) {
    if (const auto it = dep.find("unresolved"); it != dep.end() && it->is_boolean()) {
        return it->get<bool>();
    }
    if (const auto it = dep.find("resolved"); it != dep.end() && it->is_boolean()) {
        return !it->get<bool>();
    }
    if (const auto it = dep.find("targetId");
        it != dep.end() && it->is_string() && !it->get<std::string>().empty()) {
        return false;
    }
    if (const auto it = dep.find("resolvedId");
        it != dep.end() && it->is_string() && !it->get<std::string>().empty()) {
        return false;
    }
    return true;
}

DependencyObs parse_string_dependency(std::string_view text, std::string_view fallback_role) {
    DependencyObs obs;
    obs.raw = std::string(text);
    obs.role = std::string(fallback_role);
    obs.unresolved = true;

    const std::string trimmed = trim_copy(text);
    std::size_t split = 0;
    while (split < trimmed.size()) {
        const char c = trimmed[split];
        if (std::isspace(static_cast<unsigned char>(c)) != 0 ||
            c == '<' || c == '>' || c == '=' || c == '!' || c == '~' || c == '^') {
            break;
        }
        ++split;
    }
    obs.name = trimmed.substr(0, split);
    obs.version_expression = trim_copy(std::string_view(trimmed).substr(split));
    return obs;
}

DependencyObs parse_object_dependency(const Json &dep,
                                      std::string_view fallback_name,
                                      std::string_view fallback_role) {
    DependencyObs obs;
    obs.raw = dep;
    obs.name = first_non_empty_string(dep, {"name", "package", "target"});
    if (obs.name.empty()) {
        obs.name = std::string(fallback_name);
    }
    obs.provider = json_string(dep, "provider");
    obs.registry = json_string(dep, "registry");
    obs.version_expression = first_non_empty_string(
        dep,
        {"versionExpression", "version_expression", "versionExpr", "version_expr",
         "version", "constraint", "range", "spec", "req", "requirement"});
    obs.role = first_non_empty_string(dep, {"role", "kind", "scope", "type", "section"});
    if (obs.role.empty()) {
        obs.role = std::string(fallback_role);
    }
    for (const char *ckey : {"condition", "when", "if", "marker"}) {
        if (const auto it = dep.find(ckey); it != dep.end() && !it->is_null()) {
            if (!it->is_string() || !it->get<std::string>().empty()) {
                obs.condition = *it;
                obs.has_condition = true;
                break;
            }
        }
    }
    obs.unresolved = resolve_unresolved_flag(dep);
    return obs;
}

void collect_dependency_observations(const Json &deps, std::vector<DependencyObs> &out) {
    if (deps.is_array()) {
        for (const Json &entry : deps) {
            if (entry.is_object()) {
                out.push_back(parse_object_dependency(entry, {}, {}));
            } else if (entry.is_string()) {
                out.push_back(parse_string_dependency(entry.get<std::string>(), {}));
            }
        }
        return;
    }
    if (deps.is_object()) {
        for (auto it = deps.begin(); it != deps.end(); ++it) {
            const std::string &key = it.key();
            const Json &val = it.value();
            if (val.is_array()) {
                for (const Json &entry : val) {
                    if (entry.is_object()) {
                        out.push_back(parse_object_dependency(entry, {}, key));
                    } else if (entry.is_string()) {
                        out.push_back(parse_string_dependency(entry.get<std::string>(), key));
                    }
                }
            } else if (val.is_object()) {
                out.push_back(parse_object_dependency(val, key, {}));
            } else if (val.is_string()) {
                DependencyObs obs;
                obs.name = key;
                obs.version_expression = val.get<std::string>();
                obs.unresolved = true;
                obs.raw = Json{{key, val}};
                out.push_back(std::move(obs));
            }
        }
    }
}

void validate_dependents_selector(const std::vector<Catalog> &catalogs, const Query &query) {
    if (!query.operation.empty() && query.operation != "search" && query.operation != "dependents") {
        throw_query_error("invalid_operation",
                          "catalog_dependents received incompatible operation: " + query.operation);
    }
    if (query.name.empty()) {
        throw_query_error("missing_selector",
                          "catalog_dependents requires query.name selector");
    }
    if (!query.text.empty() && query.text != query.name) {
        throw_query_error("ambiguous_selector",
                          "catalog_dependents received conflicting name and text selectors");
    }
    if (query.provider.empty()) {
        throw_query_error("missing_source_identity",
                          "catalog_dependents requires query.provider rather than inferring source identity");
    }

    if (query.registry.empty()) {
        std::set<std::string> registries;
        for (const Catalog &catalog : catalogs) {
            if (catalog.manifest.is_object()) {
                const auto sources_it = catalog.manifest.find("sources");
                if (sources_it != catalog.manifest.end() && sources_it->is_array()) {
                    for (const Json &src : *sources_it) {
                        if (json_string(src, "provider") == query.provider) {
                            const std::string reg = json_string(src, "registry");
                            if (!reg.empty()) {
                                registries.insert(reg);
                            }
                        }
                    }
                }
            }
            if (catalog.records.is_array()) {
                for (const Json &record : catalog.records) {
                    const RecordView rec = inspect_record(record);
                    if (rec.provider == query.provider && !rec.registry.empty()) {
                        registries.insert(rec.registry);
                    }
                }
            }
        }
        if (registries.size() > 1) {
            throw_query_error("ambiguous_source_identity",
                              "multiple registries exist for provider '" + query.provider +
                                  "'; specify query.registry");
        }
    }
}

bool dependency_matches_query(const RecordView &rec, const DependencyObs &dep, const Query &query) {
    if (dep.name != query.name) {
        return false;
    }
    if (!query.role.empty() && dep.role != query.role) {
        return false;
    }

    // When the dependency declaration carries explicit provider/registry coordinates,
    // match against those coordinates; otherwise constrain to the declaring record's
    // provider/registry to avoid cross-provider same-name merging.
    if (!dep.provider.empty()) {
        if (dep.provider != query.provider) {
            return false;
        }
    } else if (rec.provider != query.provider) {
        return false;
    }

    if (!query.registry.empty()) {
        if (!dep.registry.empty()) {
            if (dep.registry != query.registry) {
                return false;
            }
        } else if (rec.registry != query.registry) {
            return false;
        }
    }
    return true;
}

struct ExportObs {
    std::string name;
    Json raw;
};

void collect_export_observations(const Json &exports, std::vector<ExportObs> &out) {
    if (exports.is_array()) {
        for (const Json &entry : exports) {
            if (entry.is_string()) {
                ExportObs obs;
                obs.name = entry.get<std::string>();
                obs.raw = entry;
                if (!obs.name.empty()) {
                    out.push_back(std::move(obs));
                }
            } else if (entry.is_object()) {
                ExportObs obs;
                obs.name = first_non_empty_string(
                    entry, {"name", "export", "symbol", "path", "subpath", "id"});
                obs.raw = entry;
                if (!obs.name.empty()) {
                    out.push_back(std::move(obs));
                }
            }
        }
        return;
    }
    if (exports.is_object()) {
        const std::string direct_name = json_string(exports, "name");
        const bool looks_like_single_entry =
            !direct_name.empty() &&
            (exports.contains("kind") || exports.contains("symbol") ||
             exports.contains("visibility") || exports.contains("signature") ||
             exports.contains("target"));
        if (looks_like_single_entry) {
            out.push_back(ExportObs{direct_name, exports});
            return;
        }
        for (auto it = exports.begin(); it != exports.end(); ++it) {
            if (!it.key().empty()) {
                out.push_back(ExportObs{it.key(), it.value()});
            }
        }
    }
}

std::string validate_exports_selector(const Query &query) {
    if (!query.operation.empty() && query.operation != "search" && query.operation != "exports") {
        throw_query_error("invalid_operation",
                          "catalog_exports received incompatible operation: " + query.operation);
    }
    if (!query.name.empty() && !query.text.empty() && query.name != query.text) {
        throw_query_error("ambiguous_selector",
                          "catalog_exports received conflicting name and text selectors");
    }
    const std::string term = !query.name.empty() ? query.name : query.text;
    if (term.empty()) {
        throw_query_error("missing_selector",
                          "catalog_exports requires query.name or query.text selector");
    }
    if (!query.registry.empty() && query.provider.empty()) {
        throw_query_error("missing_source_identity",
                          "catalog_exports requires query.provider when query.registry is set");
    }
    return term;
}

} // namespace

Json catalog_dependents(const std::vector<Catalog> &catalogs, const Query &query) {
    validate_catalog_manifests(catalogs);
    validate_dependents_selector(catalogs, query);

    struct Candidate {
        std::string sort_provider;
        std::string sort_registry;
        std::string sort_name;
        std::string sort_version;
        std::string sort_id;
        std::string sort_role;
        std::string sort_ver_expr;
        Json item;
    };

    std::vector<Candidate> matches;
    for (std::size_t cat_idx = 0; cat_idx < catalogs.size(); ++cat_idx) {
        const Catalog &catalog = catalogs[cat_idx];
        if (!catalog.records.is_array()) {
            continue;
        }
        for (const Json &record : catalog.records) {
            const RecordView rec = inspect_record(record);
            if (!record_matches_common_filters(rec, query) || rec.package == nullptr) {
                continue;
            }
            const auto deps_it = rec.package->find("dependencies");
            if (deps_it == rec.package->end() || deps_it->is_null()) {
                continue;
            }
            std::vector<DependencyObs> deps;
            collect_dependency_observations(*deps_it, deps);

            for (const DependencyObs &dep : deps) {
                if (!dependency_matches_query(rec, dep, query)) {
                    continue;
                }
                Json dep_json = Json::object();
                dep_json["name"] = dep.name;
                if (!dep.provider.empty()) {
                    dep_json["provider"] = dep.provider;
                }
                if (!dep.registry.empty()) {
                    dep_json["registry"] = dep.registry;
                }
                dep_json["versionExpression"] = dep.version_expression;
                if (dep.has_condition) {
                    dep_json["condition"] = dep.condition;
                } else {
                    dep_json["condition"] = "";
                }
                dep_json["role"] = dep.role;
                dep_json["unresolved"] = dep.unresolved;
                dep_json["raw"] = dep.raw;

                Json item = build_result_base(cat_idx, rec, query);
                item["dependency"] = std::move(dep_json);

                matches.push_back(Candidate{
                    rec.provider,
                    rec.registry,
                    rec.name,
                    rec.version,
                    rec.id,
                    dep.role,
                    dep.version_expression,
                    std::move(item),
                });
            }
        }
    }

    std::stable_sort(matches.begin(), matches.end(), [](const Candidate &a, const Candidate &b) {
        if (a.sort_provider != b.sort_provider) return a.sort_provider < b.sort_provider;
        if (a.sort_registry != b.sort_registry) return a.sort_registry < b.sort_registry;
        if (a.sort_name != b.sort_name) return a.sort_name < b.sort_name;
        if (a.sort_version != b.sort_version) return a.sort_version < b.sort_version;
        if (a.sort_id != b.sort_id) return a.sort_id < b.sort_id;
        if (a.sort_role != b.sort_role) return a.sort_role < b.sort_role;
        return a.sort_ver_expr < b.sort_ver_expr;
    });

    const std::size_t total = matches.size();
    const std::size_t keep = std::min(query.limit, total);
    Json results = Json::array();
    for (std::size_t i = 0; i < keep; ++i) {
        results.push_back(std::move(matches[i].item));
    }

    return make_response(catalogs, query, "dependents", results, total);
}

Json catalog_exports(const std::vector<Catalog> &catalogs, const Query &query) {
    validate_catalog_manifests(catalogs);
    const std::string term = validate_exports_selector(query);
    const bool wildcard_prefix = term.size() > 1 && term.back() == '*';
    const std::string wildcard_stem = wildcard_prefix ? term.substr(0, term.size() - 1) : std::string{};

    struct Candidate {
        bool is_exact = false;
        std::string export_name;
        std::string sort_provider;
        std::string sort_registry;
        std::string sort_name;
        std::string sort_version;
        std::string sort_id;
        Json item;
    };

    std::vector<Candidate> matches;
    for (std::size_t cat_idx = 0; cat_idx < catalogs.size(); ++cat_idx) {
        const Catalog &catalog = catalogs[cat_idx];
        if (!catalog.records.is_array()) {
            continue;
        }
        for (const Json &record : catalog.records) {
            const RecordView rec = inspect_record(record);
            if (!record_matches_common_filters(rec, query) || rec.package == nullptr) {
                continue;
            }
            if (!query.provider.empty() && rec.provider != query.provider) {
                continue;
            }
            if (!query.registry.empty() && rec.registry != query.registry) {
                continue;
            }

            const auto exp_it = rec.package->find("exports");
            if (exp_it == rec.package->end() || exp_it->is_null()) {
                continue;
            }

            std::vector<ExportObs> exports;
            collect_export_observations(*exp_it, exports);

            for (const ExportObs &exp : exports) {
                const bool exact = (exp.name == term);
                const bool prefix = !exact && (starts_with(exp.name, term) ||
                                              (wildcard_prefix && starts_with(exp.name, wildcard_stem)));
                if (!exact && !prefix) {
                    continue;
                }

                Json item = build_result_base(cat_idx, rec, query);
                item["match"] = exact ? "exact" : "prefix";
                item["exportName"] = exp.name;
                item["export"] = exp.raw;

                matches.push_back(Candidate{
                    exact,
                    exp.name,
                    rec.provider,
                    rec.registry,
                    rec.name,
                    rec.version,
                    rec.id,
                    std::move(item),
                });
            }
        }
    }

    std::stable_sort(matches.begin(), matches.end(), [](const Candidate &a, const Candidate &b) {
        if (a.is_exact != b.is_exact) return a.is_exact > b.is_exact;
        if (a.export_name != b.export_name) return a.export_name < b.export_name;
        if (a.sort_provider != b.sort_provider) return a.sort_provider < b.sort_provider;
        if (a.sort_registry != b.sort_registry) return a.sort_registry < b.sort_registry;
        if (a.sort_name != b.sort_name) return a.sort_name < b.sort_name;
        if (a.sort_version != b.sort_version) return a.sort_version < b.sort_version;
        return a.sort_id < b.sort_id;
    });

    const std::size_t total = matches.size();
    const std::size_t keep = std::min(query.limit, total);
    Json results = Json::array();
    for (std::size_t i = 0; i < keep; ++i) {
        results.push_back(std::move(matches[i].item));
    }

    return make_response(catalogs, query, "exports", results, total);
}

} // namespace cx::upstream_native
