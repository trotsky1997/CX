// SPDX-License-Identifier: Apache-2.0
#include "native_catalog_extensions.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace cx::upstream_native {
namespace {

constexpr std::size_t kMaxDiffDepth = 8;

const Json *find_field(const Json &obj, std::string_view key) {
    if (!obj.is_object()) {
        return nullptr;
    }
    const auto it = obj.find(std::string(key));
    if (it == obj.end()) {
        return nullptr;
    }
    return &it.value();
}

std::string get_string(const Json &obj, std::string_view key) {
    const Json *val = find_field(obj, key);
    if (val != nullptr && val->is_string()) {
        return val->get_ref<const std::string &>();
    }
    return {};
}

std::string ascii_lower(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (unsigned char ch : text) {
        out.push_back(static_cast<char>(std::tolower(ch)));
    }
    return out;
}

std::string scalar_display(const Json &val) {
    if (val.is_null()) {
        return {};
    }
    if (val.is_string()) {
        return val.get_ref<const std::string &>();
    }
    return val.dump();
}

bool is_nonempty_scalar(const Json &val) {
    if (val.is_null()) {
        return false;
    }
    if (val.is_string()) {
        return !val.get_ref<const std::string &>().empty();
    }
    return val.is_primitive();
}

std::string join_path(const std::string &base, const std::string &segment) {
    if (base.empty()) {
        return segment;
    }
    return base + "." + segment;
}

void append_unique_reason(std::vector<std::string> &reasons, std::set<std::string> &seen, std::string reason) {
    if (seen.insert(reason).second) {
        reasons.push_back(std::move(reason));
    }
}

struct IdentityKey {
    Json provider;
    Json registry;
    Json name;
    Json version;
    Json revision;
    Json variant;

    bool operator==(const IdentityKey &other) const {
        return std::tie(provider, registry, name, version, revision, variant) ==
               std::tie(other.provider, other.registry, other.name, other.version, other.revision, other.variant);
    }

    bool operator<(const IdentityKey &other) const {
        return std::tie(provider, registry, name, version, revision, variant) <
               std::tie(other.provider, other.registry, other.name, other.version, other.revision, other.variant);
    }
};

Json identity_to_json(const IdentityKey &id) {
    Json out = Json::object();
    out["provider"] = id.provider;
    out["registry"] = id.registry;
    out["name"] = id.name;
    out["version"] = id.version;
    out["revision"] = id.revision;
    out["variant"] = id.variant;
    return out;
}

Json pick_identity_field(const Json *identity_obj, const Json *pkg_obj, std::string_view key, bool fallback_to_pkg) {
    if (identity_obj != nullptr && identity_obj->is_object()) {
        if (const Json *val = find_field(*identity_obj, key); val != nullptr && !val->is_null()) {
            return *val;
        }
    }
    if (fallback_to_pkg && pkg_obj != nullptr && pkg_obj->is_object()) {
        if (const Json *val = find_field(*pkg_obj, key); val != nullptr && !val->is_null()) {
            return *val;
        }
    }
    return Json(nullptr);
}

bool extract_identity(const Json &record, IdentityKey &out, std::string &error_reason) {
    if (!record.is_object()) {
        error_reason = "record_not_object";
        return false;
    }
    if (const Json *fmt = find_field(record, "format"); fmt != nullptr) {
        if (!fmt->is_string() || fmt->get_ref<const std::string &>() != "cx-upstream-record/1") {
            error_reason = "unexpected_record_format";
            return false;
        }
    }

    const Json *identity_obj = find_field(record, "identity");
    const Json *pkg_obj = find_field(record, "package");
    if (identity_obj == nullptr && pkg_obj == nullptr) {
        error_reason = "missing_identity_and_package";
        return false;
    }

    const bool no_identity_obj = (identity_obj == nullptr || !identity_obj->is_object());
    out.provider = pick_identity_field(identity_obj, pkg_obj, "provider", true);
    out.registry = pick_identity_field(identity_obj, pkg_obj, "registry", true);
    out.name = pick_identity_field(identity_obj, pkg_obj, "name", true);
    out.version = pick_identity_field(identity_obj, pkg_obj, "version", true);
    out.revision = pick_identity_field(identity_obj, pkg_obj, "revision", no_identity_obj);
    out.variant = pick_identity_field(identity_obj, pkg_obj, "variant", no_identity_obj);

    if (!is_nonempty_scalar(out.provider) || !is_nonempty_scalar(out.name)) {
        error_reason = "missing_identity_provider_or_name";
        return false;
    }
    return true;
}

Json build_metadata_payload(const Json &record) {
    Json meta = Json::object();
    if (const Json *cap = find_field(record, "capability"); cap != nullptr) {
        meta["capability"] = *cap;
    } else {
        meta["capability"] = Json(nullptr);
    }
    if (const Json *pkg = find_field(record, "package"); pkg != nullptr) {
        meta["package"] = *pkg;
    } else {
        meta["package"] = Json(nullptr);
    }
    for (const auto &[k, v] : record.items()) {
        if (k == "format" || k == "id" || k == "sourceIds" || k == "identity" ||
            k == "capability" || k == "package" || k == "recordSha256") {
            continue;
        }
        meta[k] = v;
    }
    return meta;
}

struct WithdrawalState {
    bool withdrawn = false;
    std::vector<std::string> signals;
};

bool is_withdrawal_status_word(std::string_view value) {
    const std::string lower = ascii_lower(value);
    return lower == "withdrawn" || lower == "yanked" || lower == "retracted" ||
           lower == "revoked" || lower == "unpublished" || lower == "deleted" ||
           lower == "tombstoned";
}

void add_withdrawal_signal(WithdrawalState &state, std::string signal) {
    state.withdrawn = true;
    if (std::find(state.signals.begin(), state.signals.end(), signal) == state.signals.end()) {
        state.signals.push_back(std::move(signal));
    }
}

void inspect_withdrawal_object(const Json &obj, std::string_view prefix, WithdrawalState &state) {
    if (!obj.is_object()) {
        return;
    }

    static constexpr std::string_view kBoolFlags[] = {
        "withdrawn", "yanked", "retracted", "revoked", "unpublished", "deleted", "tombstoned"
    };
    for (std::string_view flag : kBoolFlags) {
        if (const Json *val = find_field(obj, flag); val != nullptr && val->is_boolean() && val->get<bool>()) {
            add_withdrawal_signal(state, std::string(prefix) + "." + std::string(flag));
        }
    }

    if (const Json *withdrawal_field = find_field(obj, "withdrawal"); withdrawal_field != nullptr) {
        if (withdrawal_field->is_boolean() && withdrawal_field->get<bool>()) {
            add_withdrawal_signal(state, std::string(prefix) + ".withdrawal");
        } else if (withdrawal_field->is_object() && !withdrawal_field->empty()) {
            const Json *explicit_flag = find_field(*withdrawal_field, "withdrawn");
            if (explicit_flag == nullptr || !explicit_flag->is_boolean() || explicit_flag->get<bool>()) {
                add_withdrawal_signal(state, std::string(prefix) + ".withdrawal");
            }
        }
    }

    static constexpr std::string_view kStatusFields[] = {
        "status", "state", "lifecycle", "availability"
    };
    for (std::string_view field : kStatusFields) {
        if (const Json *val = find_field(obj, field); val != nullptr && val->is_string()) {
            const std::string &str = val->get_ref<const std::string &>();
            if (is_withdrawal_status_word(str)) {
                add_withdrawal_signal(
                    state, std::string(prefix) + "." + std::string(field) + "=" + ascii_lower(str));
            }
        }
    }

    static constexpr std::string_view kTimeFields[] = {
        "yankedAt", "withdrawnAt", "unpublishedAt", "retractedAt", "revokedAt"
    };
    for (std::string_view field : kTimeFields) {
        if (const Json *val = find_field(obj, field); val != nullptr && is_nonempty_scalar(*val)) {
            add_withdrawal_signal(state, std::string(prefix) + "." + std::string(field));
        }
    }
}

WithdrawalState detect_withdrawal(const Json &record, const IdentityKey &id) {
    WithdrawalState state;
    inspect_withdrawal_object(record, "record", state);

    if (const Json *cap = find_field(record, "capability"); cap != nullptr) {
        inspect_withdrawal_object(*cap, "capability", state);
    }

    const Json *pkg = find_field(record, "package");
    if (pkg == nullptr || !pkg->is_object()) {
        return state;
    }
    inspect_withdrawal_object(*pkg, "package", state);

    if (const Json *prov = find_field(*pkg, "provenance"); prov != nullptr) {
        inspect_withdrawal_object(*prov, "package.provenance", state);
    }

    if (const Json *releases = find_field(*pkg, "releases"); releases != nullptr) {
        const std::string ver_str = scalar_display(id.version);
        if (releases->is_object() && !ver_str.empty()) {
            if (const Json *rel = find_field(*releases, ver_str); rel != nullptr) {
                inspect_withdrawal_object(*rel, "package.releases[" + ver_str + "]", state);
            }
        } else if (releases->is_array() && !id.version.is_null()) {
            for (const Json &rel : *releases) {
                if (!rel.is_object()) {
                    continue;
                }
                const Json *rel_ver = find_field(rel, "version");
                if (rel_ver != nullptr && *rel_ver == id.version) {
                    inspect_withdrawal_object(rel, "package.releases[]", state);
                }
            }
        }
    }
    return state;
}

std::vector<std::string> extract_source_ids(const Json &record) {
    std::vector<std::string> out;
    const Json *arr = find_field(record, "sourceIds");
    if (arr == nullptr || !arr->is_array()) {
        return out;
    }
    for (const Json &elem : *arr) {
        if (elem.is_string()) {
            const std::string &id = elem.get_ref<const std::string &>();
            if (std::find(out.begin(), out.end(), id) == out.end()) {
                out.push_back(id);
            }
        }
    }
    return out;
}

void merge_unique_strings(std::vector<std::string> &dst, const std::vector<std::string> &src) {
    for (const std::string &item : src) {
        if (std::find(dst.begin(), dst.end(), item) == dst.end()) {
            dst.push_back(item);
        }
    }
}

std::map<std::string, Json> build_source_index(const Json &manifest) {
    std::map<std::string, Json> index;
    const Json *sources = find_field(manifest, "sources");
    if (sources == nullptr || !sources->is_array()) {
        return index;
    }
    for (const Json &src : *sources) {
        if (!src.is_object()) {
            continue;
        }
        const std::string id = get_string(src, "id");
        if (id.empty()) {
            continue;
        }
        Json summary = Json::object();
        summary["id"] = id;
        if (const Json *p = find_field(src, "provider"); p != nullptr) {
            summary["provider"] = *p;
        }
        if (const Json *r = find_field(src, "registry"); r != nullptr) {
            summary["registry"] = *r;
        }
        if (const Json *s = find_field(src, "snapshot"); s != nullptr) {
            summary["snapshot"] = *s;
        }
        index.emplace(id, std::move(summary));
    }
    return index;
}

Json resolve_observed_sources(const std::vector<std::string> &source_ids, const std::map<std::string, Json> &index) {
    Json out = Json::array();
    for (const std::string &id : source_ids) {
        const auto it = index.find(id);
        if (it != index.end()) {
            Json entry = it->second;
            entry["observedInManifest"] = true;
            out.push_back(std::move(entry));
        } else {
            Json entry = Json::object();
            entry["id"] = id;
            entry["observedInManifest"] = false;
            out.push_back(std::move(entry));
        }
    }
    return out;
}

void collect_json_deltas(
    const Json &before,
    const Json &after,
    const std::string &path,
    std::size_t depth,
    std::size_t max_depth,
    std::vector<Json> &deltas,
    std::vector<std::string> &changed_paths) {
    if (before == after) {
        return;
    }
    if (before.is_object() && after.is_object() && depth < max_depth) {
        auto it_b = before.begin();
        auto it_a = after.begin();
        while (it_b != before.end() && it_a != after.end()) {
            if (it_b.key() < it_a.key()) {
                const std::string child = join_path(path, it_b.key());
                changed_paths.push_back(child);
                deltas.push_back(Json{{"path", child}, {"kind", "removed"}, {"before", it_b.value()}});
                ++it_b;
            } else if (it_a.key() < it_b.key()) {
                const std::string child = join_path(path, it_a.key());
                changed_paths.push_back(child);
                deltas.push_back(Json{{"path", child}, {"kind", "added"}, {"after", it_a.value()}});
                ++it_a;
            } else {
                if (it_b.value() != it_a.value()) {
                    collect_json_deltas(
                        it_b.value(), it_a.value(), join_path(path, it_b.key()),
                        depth + 1, max_depth, deltas, changed_paths);
                }
                ++it_b;
                ++it_a;
            }
        }
        while (it_b != before.end()) {
            const std::string child = join_path(path, it_b.key());
            changed_paths.push_back(child);
            deltas.push_back(Json{{"path", child}, {"kind", "removed"}, {"before", it_b.value()}});
            ++it_b;
        }
        while (it_a != after.end()) {
            const std::string child = join_path(path, it_a.key());
            changed_paths.push_back(child);
            deltas.push_back(Json{{"path", child}, {"kind", "added"}, {"after", it_a.value()}});
            ++it_a;
        }
        return;
    }
    const std::string effective_path = path.empty() ? std::string("$") : path;
    changed_paths.push_back(effective_path);
    deltas.push_back(Json{{"path", effective_path}, {"kind", "modified"}, {"before", before}, {"after", after}});
}

std::vector<std::string> summarize_changed_sections(const std::vector<std::string> &changed_paths) {
    std::set<std::string> sections;
    for (const std::string &path : changed_paths) {
        const std::size_t first_dot = path.find('.');
        if (first_dot == std::string::npos) {
            sections.insert(path);
            continue;
        }
        const std::string top = path.substr(0, first_dot);
        if (top == "package") {
            const std::size_t second_dot = path.find('.', first_dot + 1);
            if (second_dot == std::string::npos) {
                sections.insert(path);
            } else {
                sections.insert(path.substr(0, second_dot));
            }
        } else {
            sections.insert(top);
        }
    }
    return {sections.begin(), sections.end()};
}

struct RecordEntry {
    std::size_t index = 0;
    std::string record_id;
    std::string record_sha256;
    std::vector<std::string> record_ids;
    std::vector<std::string> source_ids;
    Json metadata;
    WithdrawalState withdrawal;
};

struct InvalidRecord {
    std::size_t index = 0;
    std::string record_id;
    std::string reason;
};

struct IndexedCatalog {
    std::map<std::string, Json> sources_by_id;
    std::map<IdentityKey, RecordEntry> entries;
    std::map<IdentityKey, std::vector<RecordEntry>> conflicts;
    std::vector<InvalidRecord> invalid_records;
    std::set<std::pair<std::string, std::string>> provider_registries;
    std::size_t raw_record_count = 0;
    std::size_t duplicate_identical_count = 0;
};

IndexedCatalog index_catalog(const Catalog &cat) {
    IndexedCatalog idx;
    idx.sources_by_id = build_source_index(cat.manifest);
    if (!cat.records.is_array()) {
        return idx;
    }
    idx.raw_record_count = cat.records.size();

    for (std::size_t i = 0; i < cat.records.size(); ++i) {
        const Json &rec = cat.records[i];
        IdentityKey key;
        std::string err;
        if (!extract_identity(rec, key, err)) {
            idx.invalid_records.push_back(InvalidRecord{i, get_string(rec, "id"), std::move(err)});
            continue;
        }

        idx.provider_registries.emplace(scalar_display(key.provider), scalar_display(key.registry));

        RecordEntry entry;
        entry.index = i;
        entry.record_id = get_string(rec, "id");
        entry.record_sha256 = get_string(rec, "recordSha256");
        if (!entry.record_id.empty()) {
            entry.record_ids.push_back(entry.record_id);
        }
        entry.source_ids = extract_source_ids(rec);
        entry.metadata = build_metadata_payload(rec);
        entry.withdrawal = detect_withdrawal(rec, key);

        const auto conflict_it = idx.conflicts.find(key);
        if (conflict_it != idx.conflicts.end()) {
            conflict_it->second.push_back(std::move(entry));
            continue;
        }

        const auto entry_it = idx.entries.find(key);
        if (entry_it != idx.entries.end()) {
            if (entry_it->second.metadata == entry.metadata) {
                ++idx.duplicate_identical_count;
                merge_unique_strings(entry_it->second.source_ids, entry.source_ids);
                merge_unique_strings(entry_it->second.record_ids, entry.record_ids);
            } else {
                std::vector<RecordEntry> group;
                group.push_back(std::move(entry_it->second));
                group.push_back(std::move(entry));
                idx.entries.erase(entry_it);
                idx.conflicts.emplace(std::move(key), std::move(group));
            }
            continue;
        }

        idx.entries.emplace(std::move(key), std::move(entry));
    }
    return idx;
}

void check_coverage_object(
    const Json &cov,
    std::string_view prefix,
    std::vector<std::string> &reasons,
    std::set<std::string> &seen) {
    if (!cov.is_object()) {
        return;
    }
    if (const Json *c = find_field(cov, "complete"); c != nullptr && c->is_boolean() && !c->get<bool>()) {
        append_unique_reason(reasons, seen, std::string(prefix) + "_coverage_complete_false");
    }
    if (const Json *c = find_field(cov, "isComplete"); c != nullptr && c->is_boolean() && !c->get<bool>()) {
        append_unique_reason(reasons, seen, std::string(prefix) + "_coverage_is_complete_false");
    }
    for (std::string_view flag : {"partial", "truncated", "incomplete"}) {
        if (const Json *f = find_field(cov, flag); f != nullptr && f->is_boolean() && f->get<bool>()) {
            append_unique_reason(reasons, seen, std::string(prefix) + "_coverage_" + std::string(flag));
        }
    }
    for (std::string_view key : {"status", "state"}) {
        if (const Json *s = find_field(cov, key); s != nullptr && s->is_string()) {
            const std::string lower = ascii_lower(s->get_ref<const std::string &>());
            if (lower == "partial" || lower == "incomplete" || lower == "truncated" ||
                lower == "degraded" || lower == "error" || lower == "failed") {
                append_unique_reason(reasons, seen, std::string(prefix) + "_coverage_" + lower);
            }
        }
    }
    for (std::string_view count_key : {"missingCount", "omittedCount", "skippedCount", "failedCount"}) {
        if (const Json *n = find_field(cov, count_key); n != nullptr && n->is_number() && n->get<double>() > 0.0) {
            append_unique_reason(reasons, seen, std::string(prefix) + "_coverage_" + std::string(count_key));
        }
    }
    for (std::string_view arr_key : {"missing", "missingShards", "errors", "omitted", "skipped"}) {
        if (const Json *a = find_field(cov, arr_key); a != nullptr && a->is_array() && !a->empty()) {
            append_unique_reason(reasons, seen, std::string(prefix) + "_coverage_" + std::string(arr_key));
        }
    }
}

struct CatalogHealth {
    bool complete = true;
    bool has_declared_shard_count = false;
    std::size_t declared_shard_records = 0;
    std::vector<std::string> reasons;
};

CatalogHealth evaluate_catalog_health(const Catalog &cat, const IndexedCatalog &idx, std::string_view side) {
    CatalogHealth health;
    std::set<std::string> seen;
    const std::string p(side);

    if (!cat.manifest.is_object()) {
        append_unique_reason(health.reasons, seen, p + "_manifest_not_object");
    } else {
        const std::string fmt = get_string(cat.manifest, "format");
        if (fmt != "cx-upstream-catalog/1") {
            append_unique_reason(health.reasons, seen, p + "_unexpected_manifest_format");
        }
        if (const Json *shards = find_field(cat.manifest, "shards"); shards != nullptr && shards->is_array()) {
            for (const Json &shard : *shards) {
                if (!shard.is_object()) {
                    continue;
                }
                if (const Json *rc = find_field(shard, "recordCount"); rc != nullptr && rc->is_number_unsigned()) {
                    health.has_declared_shard_count = true;
                    health.declared_shard_records += rc->get<std::size_t>();
                } else if (rc != nullptr && rc->is_number_integer() && rc->get<std::int64_t>() >= 0) {
                    health.has_declared_shard_count = true;
                    health.declared_shard_records += static_cast<std::size_t>(rc->get<std::int64_t>());
                }
            }
        }
        if (const Json *mc = find_field(cat.manifest, "coverage"); mc != nullptr) {
            check_coverage_object(*mc, p + "_manifest", health.reasons, seen);
        }
        if (const Json *sources = find_field(cat.manifest, "sources"); sources != nullptr && sources->is_array()) {
            for (const Json &src : *sources) {
                if (const Json *sc = find_field(src, "coverage"); sc != nullptr) {
                    check_coverage_object(*sc, p + "_source", health.reasons, seen);
                }
            }
        }
    }

    if (!cat.records.is_array()) {
        append_unique_reason(health.reasons, seen, p + "_records_not_array");
    } else if (health.has_declared_shard_count && health.declared_shard_records != cat.records.size()) {
        append_unique_reason(health.reasons, seen, p + "_record_count_mismatch_with_shards");
    }

    check_coverage_object(cat.coverage, p + "_catalog", health.reasons, seen);

    if (!idx.invalid_records.empty()) {
        append_unique_reason(health.reasons, seen, p + "_invalid_records");
    }
    if (!idx.conflicts.empty()) {
        append_unique_reason(health.reasons, seen, p + "_duplicate_contradictory_identities");
    }

    health.complete = health.reasons.empty();
    return health;
}

Json build_snapshot_summary(
    const Catalog &cat,
    const IndexedCatalog &idx,
    const CatalogHealth &health) {
    Json out = Json::object();
    out["root"] = cat.root.empty() ? std::string() : u8(cat.root);
    out["format"] = cat.manifest.is_object() ? Json(get_string(cat.manifest, "format")) : Json(nullptr);
    if (const Json *snap = find_field(cat.manifest, "snapshotId"); snap != nullptr) {
        out["snapshotId"] = *snap;
    } else {
        out["snapshotId"] = Json(nullptr);
    }
    if (const Json *sources = find_field(cat.manifest, "sources"); sources != nullptr && sources->is_array()) {
        out["sources"] = *sources;
    } else {
        out["sources"] = Json::array();
    }
    out["recordCount"] = idx.raw_record_count;
    out["uniqueIdentities"] = idx.entries.size() + idx.conflicts.size();
    out["duplicateIdenticalRecords"] = idx.duplicate_identical_count;
    out["conflictedIdentities"] = idx.conflicts.size();
    out["invalidRecords"] = idx.invalid_records.size();
    out["declaredShardRecordCount"] =
        health.has_declared_shard_count ? Json(health.declared_shard_records) : Json(nullptr);
    return out;
}

Json provider_registry_list(const std::set<std::pair<std::string, std::string>> &items) {
    Json out = Json::array();
    for (const auto &[provider, registry] : items) {
        out.push_back(Json{{"provider", provider}, {"registry", registry}});
    }
    return out;
}

Json build_coverage_side(const Catalog &cat, const IndexedCatalog &idx) {
    Json out = Json::object();
    out["catalog"] = cat.coverage;
    if (const Json *mc = find_field(cat.manifest, "coverage"); mc != nullptr) {
        out["manifest"] = *mc;
    } else {
        out["manifest"] = Json(nullptr);
    }
    Json source_cov = Json::array();
    if (const Json *sources = find_field(cat.manifest, "sources"); sources != nullptr && sources->is_array()) {
        for (const Json &src : *sources) {
            if (!src.is_object()) {
                continue;
            }
            Json entry = Json::object();
            entry["id"] = get_string(src, "id");
            if (const Json *sc = find_field(src, "coverage"); sc != nullptr) {
                entry["coverage"] = *sc;
            } else {
                entry["coverage"] = Json(nullptr);
            }
            source_cov.push_back(std::move(entry));
        }
    }
    out["sources"] = std::move(source_cov);
    out["providerRegistries"] = provider_registry_list(idx.provider_registries);
    return out;
}

Json build_observed_sources_pair(
    const std::vector<std::string> *before_ids,
    const std::map<std::string, Json> &before_index,
    const std::vector<std::string> *after_ids,
    const std::map<std::string, Json> &after_index) {
    Json out = Json::object();
    out["before"] = before_ids != nullptr ? resolve_observed_sources(*before_ids, before_index) : Json::array();
    out["after"] = after_ids != nullptr ? resolve_observed_sources(*after_ids, after_index) : Json::array();
    return out;
}

Json build_conflict_item(
    std::string_view side,
    const IdentityKey &key,
    const std::vector<RecordEntry> &group,
    const std::map<std::string, Json> &source_index,
    const IndexedCatalog &other_side) {
    std::set<std::string> diff_paths_set;
    for (std::size_t i = 1; i < group.size(); ++i) {
        std::vector<Json> deltas;
        std::vector<std::string> paths;
        collect_json_deltas(group[0].metadata, group[i].metadata, "", 0, kMaxDiffDepth, deltas, paths);
        for (std::string &p : paths) {
            diff_paths_set.insert(std::move(p));
        }
    }

    Json candidates = Json::array();
    for (const RecordEntry &cand : group) {
        Json item = Json::object();
        item["index"] = cand.index;
        item["recordId"] = cand.record_id;
        item["recordSha256"] = cand.record_sha256;
        item["sourceIds"] = cand.source_ids;
        item["observedSources"] = resolve_observed_sources(cand.source_ids, source_index);
        item["withdrawn"] = cand.withdrawal.withdrawn;
        candidates.push_back(std::move(item));
    }

    std::string other_status = "absent";
    if (other_side.conflicts.count(key) > 0) {
        other_status = "conflicted";
    } else if (other_side.entries.count(key) > 0) {
        other_status = "valid";
    }

    Json out = Json::object();
    out["kind"] = "duplicate_contradictory_identity";
    out["side"] = std::string(side);
    out["identity"] = identity_to_json(key);
    out["candidateCount"] = group.size();
    out["otherSideStatus"] = other_status;
    out["differingPaths"] = std::vector<std::string>(diff_paths_set.begin(), diff_paths_set.end());
    out["candidates"] = std::move(candidates);
    return out;
}

void append_side_conflicts(
    std::string_view side,
    const IndexedCatalog &self,
    const IndexedCatalog &other,
    std::size_t limit,
    Json &conflicts_out,
    std::size_t &conflicts_total) {
    for (const auto &[key, group] : self.conflicts) {
        ++conflicts_total;
        if (conflicts_out.size() < limit) {
            conflicts_out.push_back(build_conflict_item(side, key, group, self.sources_by_id, other));
        }
    }
    for (const InvalidRecord &inv : self.invalid_records) {
        ++conflicts_total;
        if (conflicts_out.size() < limit) {
            conflicts_out.push_back(Json{
                {"kind", "invalid_record"},
                {"side", std::string(side)},
                {"index", inv.index},
                {"recordId", inv.record_id},
                {"reason", inv.reason}
            });
        }
    }
}

} // namespace

Json diff_catalogs(const Catalog &before, const Catalog &after, std::size_t limit) {
    const IndexedCatalog before_idx = index_catalog(before);
    const IndexedCatalog after_idx = index_catalog(after);
    const CatalogHealth before_health = evaluate_catalog_health(before, before_idx, "before");
    const CatalogHealth after_health = evaluate_catalog_health(after, after_idx, "after");

    Json added = Json::array();
    Json changed = Json::array();
    Json removed = Json::array();
    Json withdrawals = Json::array();
    Json conflicts = Json::array();

    std::size_t added_total = 0;
    std::size_t changed_total = 0;
    std::size_t removed_total = 0;
    std::size_t withdrawals_total = 0;
    std::size_t unchanged_total = 0;
    std::size_t conflicts_total = 0;
    std::size_t added_withdrawn_total = 0;

    append_side_conflicts("before", before_idx, after_idx, limit, conflicts, conflicts_total);
    append_side_conflicts("after", after_idx, before_idx, limit, conflicts, conflicts_total);

    std::set<IdentityKey> all_conflicted_ids;
    for (const auto &kv : before_idx.conflicts) {
        all_conflicted_ids.insert(kv.first);
    }
    for (const auto &kv : after_idx.conflicts) {
        all_conflicted_ids.insert(kv.first);
    }

    auto emit_removed = [&](const IdentityKey &key, const RecordEntry &b) {
        if (after_idx.conflicts.count(key) > 0) {
            return;
        }
        ++removed_total;
        if (removed.size() < limit) {
            Json item = Json::object();
            item["identity"] = identity_to_json(key);
            item["beforeRecordId"] = b.record_id;
            item["beforeRecordSha256"] = b.record_sha256;
            item["beforeSourceIds"] = b.source_ids;
            item["observedSources"] =
                build_observed_sources_pair(&b.source_ids, before_idx.sources_by_id, nullptr, after_idx.sources_by_id);
            item["beforeWithdrawn"] = b.withdrawal.withdrawn;
            if (b.withdrawal.withdrawn) {
                item["withdrawalSignals"] = b.withdrawal.signals;
            }
            item["capability"] = b.metadata["capability"];
            item["package"] = b.metadata["package"];
            removed.push_back(std::move(item));
        }
    };

    auto emit_added = [&](const IdentityKey &key, const RecordEntry &a) {
        if (before_idx.conflicts.count(key) > 0) {
            return;
        }
        ++added_total;
        if (added.size() < limit) {
            Json item = Json::object();
            item["identity"] = identity_to_json(key);
            item["afterRecordId"] = a.record_id;
            item["afterRecordSha256"] = a.record_sha256;
            item["afterSourceIds"] = a.source_ids;
            item["observedSources"] =
                build_observed_sources_pair(nullptr, before_idx.sources_by_id, &a.source_ids, after_idx.sources_by_id);
            item["withdrawn"] = a.withdrawal.withdrawn;
            if (a.withdrawal.withdrawn) {
                item["withdrawalSignals"] = a.withdrawal.signals;
            }
            item["capability"] = a.metadata["capability"];
            item["package"] = a.metadata["package"];
            added.push_back(std::move(item));
        }
        if (a.withdrawal.withdrawn) {
            ++added_withdrawn_total;
            ++withdrawals_total;
            if (withdrawals.size() < limit) {
                Json w = Json::object();
                w["transition"] = "added_withdrawn";
                w["identity"] = identity_to_json(key);
                w["afterRecordId"] = a.record_id;
                w["afterRecordSha256"] = a.record_sha256;
                w["afterSourceIds"] = a.source_ids;
                w["observedSources"] = build_observed_sources_pair(
                    nullptr, before_idx.sources_by_id, &a.source_ids, after_idx.sources_by_id);
                w["afterSignals"] = a.withdrawal.signals;
                withdrawals.push_back(std::move(w));
            }
        }
    };

    auto it_b = before_idx.entries.begin();
    auto it_a = after_idx.entries.begin();
    while (it_b != before_idx.entries.end() && it_a != after_idx.entries.end()) {
        if (it_b->first < it_a->first) {
            emit_removed(it_b->first, it_b->second);
            ++it_b;
        } else if (it_a->first < it_b->first) {
            emit_added(it_a->first, it_a->second);
            ++it_a;
        } else {
            const IdentityKey &key = it_b->first;
            const RecordEntry &b = it_b->second;
            const RecordEntry &a = it_a->second;
            const bool withdrawal_changed = (b.withdrawal.withdrawn != a.withdrawal.withdrawn);
            const bool metadata_changed = (b.metadata != a.metadata);

            if (!withdrawal_changed && !metadata_changed) {
                ++unchanged_total;
            } else {
                std::vector<Json> deltas;
                std::vector<std::string> changed_paths;
                collect_json_deltas(b.metadata, a.metadata, "", 0, kMaxDiffDepth, deltas, changed_paths);
                std::vector<std::string> sections = summarize_changed_sections(changed_paths);

                Json common = Json::object();
                common["identity"] = identity_to_json(key);
                common["beforeRecordId"] = b.record_id;
                common["afterRecordId"] = a.record_id;
                common["beforeRecordSha256"] = b.record_sha256;
                common["afterRecordSha256"] = a.record_sha256;
                common["beforeSourceIds"] = b.source_ids;
                common["afterSourceIds"] = a.source_ids;
                common["observedSources"] = build_observed_sources_pair(
                    &b.source_ids, before_idx.sources_by_id, &a.source_ids, after_idx.sources_by_id);
                common["changedSections"] = std::move(sections);
                common["changedFields"] = std::move(changed_paths);
                common["changes"] = std::move(deltas);

                if (withdrawal_changed) {
                    ++withdrawals_total;
                    if (withdrawals.size() < limit) {
                        common["transition"] = a.withdrawal.withdrawn ? "withdrawn" : "reinstated";
                        common["beforeWithdrawn"] = b.withdrawal.withdrawn;
                        common["afterWithdrawn"] = a.withdrawal.withdrawn;
                        common["beforeSignals"] = b.withdrawal.signals;
                        common["afterSignals"] = a.withdrawal.signals;
                        withdrawals.push_back(std::move(common));
                    }
                } else {
                    ++changed_total;
                    if (changed.size() < limit) {
                        common["withdrawn"] = a.withdrawal.withdrawn;
                        changed.push_back(std::move(common));
                    }
                }
            }
            ++it_b;
            ++it_a;
        }
    }
    while (it_b != before_idx.entries.end()) {
        emit_removed(it_b->first, it_b->second);
        ++it_b;
    }
    while (it_a != after_idx.entries.end()) {
        emit_added(it_a->first, it_a->second);
        ++it_a;
    }

    std::set<std::pair<std::string, std::string>> shared_pr;
    std::set<std::pair<std::string, std::string>> only_before_pr;
    std::set<std::pair<std::string, std::string>> only_after_pr;
    std::set_intersection(
        before_idx.provider_registries.begin(), before_idx.provider_registries.end(),
        after_idx.provider_registries.begin(), after_idx.provider_registries.end(),
        std::inserter(shared_pr, shared_pr.begin()));
    std::set_difference(
        before_idx.provider_registries.begin(), before_idx.provider_registries.end(),
        after_idx.provider_registries.begin(), after_idx.provider_registries.end(),
        std::inserter(only_before_pr, only_before_pr.begin()));
    std::set_difference(
        after_idx.provider_registries.begin(), after_idx.provider_registries.end(),
        before_idx.provider_registries.begin(), before_idx.provider_registries.end(),
        std::inserter(only_after_pr, only_after_pr.begin()));

    const bool trunc_added = added.size() < added_total;
    const bool trunc_changed = changed.size() < changed_total;
    const bool trunc_removed = removed.size() < removed_total;
    const bool trunc_withdrawals = withdrawals.size() < withdrawals_total;
    const bool trunc_conflicts = conflicts.size() < conflicts_total;
    const bool any_truncated =
        trunc_added || trunc_changed || trunc_removed || trunc_withdrawals || trunc_conflicts;

    std::vector<std::string> completeness_reasons;
    std::set<std::string> reason_seen;
    for (const std::string &r : before_health.reasons) {
        append_unique_reason(completeness_reasons, reason_seen, r);
    }
    for (const std::string &r : after_health.reasons) {
        append_unique_reason(completeness_reasons, reason_seen, r);
    }
    if (!only_before_pr.empty() || !only_after_pr.empty()) {
        append_unique_reason(completeness_reasons, reason_seen, "provider_registry_scope_changed");
    }
    const bool comparison_complete = before_health.complete && after_health.complete;
    if (any_truncated) {
        append_unique_reason(completeness_reasons, reason_seen, "results_truncated_by_limit");
    }

    Json out = Json::object();
    out["format"] = "cx-native-catalog-diff/1";
    out["consumption"] = Json{
        {"allowed", false},
        {"reason", "observation_only_metadata_diff"}
    };
    out["policy"] = Json{
        {"identityFields", {"provider", "registry", "name", "version", "revision", "variant"}},
        {"equality", "structured_json"},
        {"hashesUsedForEquality", false},
        {"createsBaseline", false},
        {"resolvesDependencies", false},
        {"crossProviderAliases", false},
        {"sourceProofClaimed", false},
        {"platformProofClaimed", false}
    };
    out["limit"] = limit;
    out["truncated"] = any_truncated;
    out["truncatedByCategory"] = Json{
        {"added", trunc_added},
        {"changed", trunc_changed},
        {"removed", trunc_removed},
        {"withdrawals", trunc_withdrawals},
        {"conflicts", trunc_conflicts}
    };
    out["completeness"] = Json{
        {"complete", comparison_complete && !any_truncated},
        {"comparisonComplete", comparison_complete},
        {"resultComplete", !any_truncated},
        {"beforeComplete", before_health.complete},
        {"afterComplete", after_health.complete},
        {"hasConflicts", conflicts_total > 0},
        {"hasInvalidRecords", (before_idx.invalid_records.size() + after_idx.invalid_records.size()) > 0},
        {"reasons", completeness_reasons}
    };
    out["before"] = build_snapshot_summary(before, before_idx, before_health);
    out["after"] = build_snapshot_summary(after, after_idx, after_health);
    out["coverage"] = Json{
        {"before", build_coverage_side(before, before_idx)},
        {"after", build_coverage_side(after, after_idx)},
        {"sharedProviderRegistries", provider_registry_list(shared_pr)},
        {"onlyInBeforeProviderRegistries", provider_registry_list(only_before_pr)},
        {"onlyInAfterProviderRegistries", provider_registry_list(only_after_pr)}
    };
    out["totals"] = Json{
        {"beforeRecords", before_idx.raw_record_count},
        {"afterRecords", after_idx.raw_record_count},
        {"beforeIdentities", before_idx.entries.size() + before_idx.conflicts.size()},
        {"afterIdentities", after_idx.entries.size() + after_idx.conflicts.size()},
        {"added", added_total},
        {"changed", changed_total},
        {"removed", removed_total},
        {"withdrawals", withdrawals_total},
        {"unchanged", unchanged_total},
        {"conflicts", conflicts_total},
        {"conflictedIdentities", all_conflicted_ids.size()},
        {"invalidRecords", before_idx.invalid_records.size() + after_idx.invalid_records.size()},
        {"addedWithdrawn", added_withdrawn_total}
    };
    out["returned"] = Json{
        {"added", added.size()},
        {"changed", changed.size()},
        {"removed", removed.size()},
        {"withdrawals", withdrawals.size()},
        {"conflicts", conflicts.size()}
    };
    out["added"] = std::move(added);
    out["changed"] = std::move(changed);
    out["removed"] = std::move(removed);
    out["withdrawals"] = std::move(withdrawals);
    out["conflicts"] = std::move(conflicts);
    return out;
}

} // namespace cx::upstream_native
