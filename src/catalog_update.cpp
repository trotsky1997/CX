// SPDX-License-Identifier: Apache-2.0
#include "catalog_flow.hpp"

#include <algorithm>
#include <cstddef>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::upstream_native {
namespace {

bool is_ascii_whitespace(const unsigned char ch) {
    return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\f' || ch == '\v';
}

bool is_valid_id_string(std::string_view text) {
    if (text.empty()) {
        return false;
    }
    for (const unsigned char ch : text) {
        if (!is_ascii_whitespace(ch)) {
            return true;
        }
    }
    return false;
}

bool add_bounded(std::size_t& total, const std::size_t add, const std::size_t max_bytes) {
    if (add > max_bytes || total > max_bytes - add) {
        return false;
    }
    total += add;
    return true;
}

bool append_json_string_size(std::size_t& total, std::string_view text, const std::size_t max_bytes) {
    if (!add_bounded(total, 2, max_bytes)) {
        return false;
    }
    for (const unsigned char ch : text) {
        std::size_t ch_len = 1;
        switch (ch) {
            case '"':
            case '\\':
            case '\b':
            case '\f':
            case '\n':
            case '\r':
            case '\t':
                ch_len = 2;
                break;
            default:
                if (ch < 0x20u) {
                    ch_len = 6;
                }
                break;
        }
        if (!add_bounded(total, ch_len, max_bytes)) {
            return false;
        }
    }
    return true;
}

bool measure_json_bounds(
    const Json& root,
    const std::size_t max_bytes,
    const std::size_t max_depth,
    std::size_t& out_bytes) {
    struct Frame {
        const Json* node;
        std::size_t depth;
    };

    std::vector<Frame> stack;
    stack.push_back(Frame{&root, 0});
    out_bytes = 0;

    while (!stack.empty()) {
        const Frame frame = stack.back();
        stack.pop_back();
        const Json* node = frame.node;

        if (node->is_object()) {
            const std::size_t next_depth = frame.depth + 1;
            if (next_depth > max_depth) {
                return false;
            }
            const std::size_t count = node->size();
            const std::size_t framing = 2 + (count > 0 ? count - 1 : 0);
            if (!add_bounded(out_bytes, framing, max_bytes)) {
                return false;
            }
            for (auto it = node->begin(); it != node->end(); ++it) {
                if (!append_json_string_size(out_bytes, it.key(), max_bytes)) {
                    return false;
                }
                if (!add_bounded(out_bytes, 1, max_bytes)) {
                    return false;
                }
                stack.push_back(Frame{&it.value(), next_depth});
            }
        } else if (node->is_array()) {
            const std::size_t next_depth = frame.depth + 1;
            if (next_depth > max_depth) {
                return false;
            }
            const std::size_t count = node->size();
            const std::size_t framing = 2 + (count > 0 ? count - 1 : 0);
            if (!add_bounded(out_bytes, framing, max_bytes)) {
                return false;
            }
            for (const Json& elem : *node) {
                stack.push_back(Frame{&elem, next_depth});
            }
        } else if (node->is_string()) {
            if (!append_json_string_size(out_bytes, node->get_ref<const string&>(), max_bytes)) {
                return false;
            }
        } else if (node->is_null()) {
            if (!add_bounded(out_bytes, 4, max_bytes)) {
                return false;
            }
        } else if (node->is_boolean()) {
            if (!add_bounded(out_bytes, node->get<bool>() ? 4 : 5, max_bytes)) {
                return false;
            }
        } else {
            const string serialized = node->dump();
            if (!add_bounded(out_bytes, serialized.size(), max_bytes)) {
                return false;
            }
        }
    }
    return true;
}

void require_json_bounds(
    const Json& value,
    const std::size_t max_bytes,
    const std::size_t max_depth,
    const char* label) {
    std::size_t measured = 0;
    if (!measure_json_bounds(value, max_bytes, max_depth, measured)) {
        cx::fail("catalog_bounds_exceeded", string(label) + " exceeds configured bounds");
    }
}

void validate_optional_string_field(const Json& rec, const char* field, const char* context) {
    if (rec.contains(field) && !rec[field].is_null() && !rec[field].is_string()) {
        cx::fail("catalog_invalid_record", string(context) + " record field '" + field + "' must be a string");
    }
}

string extract_validated_record_id(const Json& rec, const char* context) {
    if (!rec.is_object()) {
        cx::fail("catalog_invalid_record", string(context) + " record must be a JSON object");
    }
    if (!rec.contains("id") || !rec["id"].is_string()) {
        cx::fail("catalog_invalid_record", string(context) + " record requires explicit string 'id'");
    }
    const string& id = rec["id"].get_ref<const string&>();
    if (!is_valid_id_string(id)) {
        cx::fail("catalog_invalid_record", string(context) + " record 'id' must not be empty");
    }
    validate_optional_string_field(rec, "provider", context);
    validate_optional_string_field(rec, "registry", context);
    validate_optional_string_field(rec, "name", context);
    validate_optional_string_field(rec, "version", context);
    return id;
}

bool is_record_withdrawn(const Json& rec) {
    if (rec.contains("withdrawn") && rec["withdrawn"].is_boolean() && rec["withdrawn"].get<bool>()) {
        return true;
    }
    if (rec.contains("status") && rec["status"].is_string() && rec["status"].get_ref<const string&>() == "withdrawn") {
        return true;
    }
    return false;
}

Json make_withdrawn_record(const Json& rec, const string& snapshot_id) {
    Json updated = rec;
    updated["withdrawn"] = true;
    updated["status"] = "withdrawn";
    updated["withdrawn_snapshot"] = snapshot_id;
    return updated;
}

std::set<string> extract_manifest_withdrawn_ids(const Json& manifest) {
    std::set<string> ids;
    if (!manifest.is_object() || !manifest.contains("withdrawn")) {
        return ids;
    }
    const Json& withdrawn = manifest["withdrawn"];
    if (!withdrawn.is_array()) {
        cx::fail("catalog_invalid_manifest", "manifest 'withdrawn' must be an array");
    }
    for (const Json& entry : withdrawn) {
        if (entry.is_string()) {
            const string& id = entry.get_ref<const string&>();
            if (!is_valid_id_string(id)) {
                cx::fail("catalog_invalid_manifest", "manifest 'withdrawn' contains empty id");
            }
            ids.insert(id);
        } else if (entry.is_object() && entry.contains("id") && entry["id"].is_string()) {
            const string& id = entry["id"].get_ref<const string&>();
            if (!is_valid_id_string(id)) {
                cx::fail("catalog_invalid_manifest", "manifest 'withdrawn' contains empty id");
            }
            ids.insert(id);
        } else {
            cx::fail("catalog_invalid_manifest", "manifest 'withdrawn' entries must be id strings or objects with 'id'");
        }
    }
    return ids;
}

std::map<string, Json> parse_delta_records(
    const Json& delta,
    const char* key,
    const Bounds& bounds) {
    std::map<string, Json> out;
    if (!delta.contains(key)) {
        return out;
    }
    const Json& arr = delta[key];
    if (!arr.is_array()) {
        cx::fail("catalog_update_invalid_delta", string("delta '") + key + "' must be an array");
    }
    if (bounds.max_depth == 0) {
        cx::fail("catalog_bounds_exceeded", "max_depth does not allow catalog records");
    }
    for (const Json& rec : arr) {
        const string id = extract_validated_record_id(rec, key);
        require_json_bounds(rec, bounds.max_shard_bytes, bounds.max_depth - 1, key);
        if (!out.emplace(id, rec).second) {
            cx::fail("catalog_update_duplicate", string("duplicate record id in delta '") + key + "': " + id);
        }
    }
    return out;
}

std::set<string> parse_delta_ids(const Json& delta, const char* key) {
    std::set<string> out;
    if (!delta.contains(key)) {
        return out;
    }
    const Json& arr = delta[key];
    if (!arr.is_array()) {
        cx::fail("catalog_update_invalid_delta", string("delta '") + key + "' must be an array");
    }
    for (const Json& item : arr) {
        if (!item.is_string()) {
            cx::fail("catalog_update_invalid_delta", string("delta '") + key + "' entries must be id strings");
        }
        const string& id = item.get_ref<const string&>();
        if (!is_valid_id_string(id)) {
            cx::fail("catalog_update_invalid_delta", string("delta '") + key + "' contains empty id");
        }
        if (!out.insert(id).second) {
            cx::fail("catalog_update_duplicate", string("duplicate id in delta '") + key + "': " + id);
        }
    }
    return out;
}

void reject_id_overlap(const std::set<string>& a, const std::set<string>& b, const char* label_a, const char* label_b) {
    for (const string& id : a) {
        if (b.contains(id)) {
            cx::fail(
                "catalog_update_conflict",
                string("contradictory delta operations '") + label_a + "' and '" + label_b + "' for id: " + id);
        }
    }
}

void reject_map_set_overlap(
    const std::map<string, Json>& a,
    const std::set<string>& b,
    const char* label_a,
    const char* label_b) {
    for (const auto& [id, _] : a) {
        if (b.contains(id)) {
            cx::fail(
                "catalog_update_conflict",
                string("contradictory delta operations '") + label_a + "' and '" + label_b + "' for id: " + id);
        }
    }
}

void reject_map_overlap(
    const std::map<string, Json>& a,
    const std::map<string, Json>& b,
    const char* label_a,
    const char* label_b) {
    for (const auto& [id, _] : a) {
        if (b.contains(id)) {
            cx::fail(
                "catalog_update_conflict",
                string("contradictory delta operations '") + label_a + "' and '" + label_b + "' for id: " + id);
        }
    }
}

void record_active_dimensions(
    const Json& rec,
    std::map<string, std::size_t>& provider_counts,
    std::set<string>& registries) {
    if (rec.contains("provider") && rec["provider"].is_string()) {
        const string& provider = rec["provider"].get_ref<const string&>();
        if (!provider.empty()) {
            ++provider_counts[provider];
        }
    }
    if (rec.contains("registry") && rec["registry"].is_string()) {
        const string& registry = rec["registry"].get_ref<const string&>();
        if (!registry.empty()) {
            registries.insert(registry);
        }
    }
}

} // namespace

Catalog update_catalog(
    const Catalog& base,
    const Json& delta,
    const string& snapshot_id,
    const Bounds& bounds) {
    if (!is_valid_id_string(snapshot_id)) {
        cx::fail("catalog_update_invalid_snapshot", "snapshot_id must not be empty");
    }
    if (!delta.is_object()) {
        cx::fail("catalog_update_invalid_delta", "delta must be a JSON object");
    }
    if (!base.records.is_array()) {
        cx::fail("catalog_invalid_base", "base catalog records must be an array");
    }
    if (!base.manifest.is_null() && !base.manifest.is_object()) {
        cx::fail("catalog_invalid_base", "base catalog manifest must be an object or null");
    }
    if (!base.coverage.is_null() && !base.coverage.is_object()) {
        cx::fail("catalog_invalid_base", "base catalog coverage must be an object or null");
    }
    if (bounds.max_depth == 0) {
        cx::fail("catalog_bounds_exceeded", "max_depth must be at least 1 for catalog objects");
    }

    const std::size_t delta_limit = std::min({bounds.max_shard_bytes, bounds.max_expanded_bytes, bounds.max_total_bytes});
    require_json_bounds(delta, delta_limit, bounds.max_depth, "delta");
    require_json_bounds(base.manifest, bounds.max_total_bytes, bounds.max_depth, "base.manifest");
    require_json_bounds(base.coverage, bounds.max_total_bytes, bounds.max_depth, "base.coverage");

    if (delta.contains("sources") && !delta["sources"].is_array() && !delta["sources"].is_object()) {
        cx::fail("catalog_update_invalid_delta", "delta 'sources' must be an array or object");
    }
    if (delta.contains("coverage") && !delta["coverage"].is_object()) {
        cx::fail("catalog_update_invalid_delta", "delta 'coverage' must be an object");
    }

    const std::map<string, Json> added_by_id = parse_delta_records(delta, "added", bounds);
    const std::map<string, Json> changed_by_id = parse_delta_records(delta, "changed", bounds);
    const std::set<string> removed_ids = parse_delta_ids(delta, "removed");
    const std::set<string> withdrawn_ids = parse_delta_ids(delta, "withdrawn");

    reject_map_overlap(added_by_id, changed_by_id, "added", "changed");
    reject_map_set_overlap(added_by_id, removed_ids, "added", "removed");
    reject_map_set_overlap(added_by_id, withdrawn_ids, "added", "withdrawn");
    reject_map_set_overlap(changed_by_id, removed_ids, "changed", "removed");
    reject_map_set_overlap(changed_by_id, withdrawn_ids, "changed", "withdrawn");
    reject_id_overlap(removed_ids, withdrawn_ids, "removed", "withdrawn");

    std::set<string> base_withdrawn_ids = extract_manifest_withdrawn_ids(base.manifest);
    std::map<string, std::size_t> base_index_by_id;
    std::vector<string> base_ids;
    base_ids.reserve(base.records.size());

    for (std::size_t i = 0; i < base.records.size(); ++i) {
        const Json& rec = base.records[i];
        const string id = extract_validated_record_id(rec, "base");
        if (!base_index_by_id.emplace(id, i).second) {
            cx::fail("catalog_duplicate_record", "duplicate record id in base catalog: " + id);
        }
        if (is_record_withdrawn(rec)) {
            base_withdrawn_ids.insert(id);
        }
        base_ids.push_back(id);
    }

    for (const auto& [id, _] : added_by_id) {
        if (base_index_by_id.contains(id) || base_withdrawn_ids.contains(id)) {
            cx::fail("catalog_update_duplicate", "cannot add record id that already exists in base: " + id);
        }
    }
    for (const auto& [id, _] : changed_by_id) {
        if (!base_index_by_id.contains(id)) {
            cx::fail("catalog_update_absent", "cannot change absent record id: " + id);
        }
    }
    std::size_t removed_from_records = 0;
    for (const string& id : removed_ids) {
        if (base_index_by_id.contains(id)) {
            ++removed_from_records;
        } else if (!base_withdrawn_ids.contains(id)) {
            cx::fail("catalog_update_absent", "cannot remove absent record id: " + id);
        }
    }
    for (const string& id : withdrawn_ids) {
        if (!base_index_by_id.contains(id) && !base_withdrawn_ids.contains(id)) {
            cx::fail("catalog_update_absent", "cannot withdraw absent record id: " + id);
        }
        if (base_withdrawn_ids.contains(id)) {
            cx::fail("catalog_update_duplicate", "record id is already withdrawn: " + id);
        }
    }

    const std::size_t kept_count = base.records.size() - removed_from_records;
    if (kept_count > bounds.max_records || added_by_id.size() > bounds.max_records - kept_count) {
        cx::fail("catalog_bounds_exceeded", "updated record count exceeds Bounds::max_records");
    }
    const std::size_t final_record_count = kept_count + added_by_id.size();

    std::set<string> result_withdrawn_ids = base_withdrawn_ids;
    for (const string& id : removed_ids) {
        result_withdrawn_ids.erase(id);
    }
    for (const auto& [id, rec] : changed_by_id) {
        if (is_record_withdrawn(rec)) {
            result_withdrawn_ids.insert(id);
        } else {
            result_withdrawn_ids.erase(id);
        }
    }
    for (const string& id : withdrawn_ids) {
        result_withdrawn_ids.insert(id);
    }
    for (const auto& [id, rec] : added_by_id) {
        if (is_record_withdrawn(rec)) {
            result_withdrawn_ids.insert(id);
        }
    }

    std::map<string, Json> withdrawn_updates;
    std::map<string, std::size_t> provider_counts;
    std::set<string> registries;
    std::size_t active_count = 0;
    std::size_t records_withdrawn_count = 0;
    std::size_t projected_records_bytes = 2;
    std::size_t accounted_records = 0;

    const auto account_record = [&](const Json& rec, const bool withdrawn_flag) {
        std::size_t rec_bytes = 0;
        if (!measure_json_bounds(rec, bounds.max_shard_bytes, bounds.max_depth - 1, rec_bytes)) {
            cx::fail("catalog_bounds_exceeded", "catalog record exceeds shard or depth bounds");
        }
        const std::size_t comma = accounted_records > 0 ? 1 : 0;
        if (!add_bounded(projected_records_bytes, comma, bounds.max_expanded_bytes) ||
            !add_bounded(projected_records_bytes, rec_bytes, bounds.max_expanded_bytes)) {
            cx::fail("catalog_bounds_exceeded", "updated records exceed Bounds::max_expanded_bytes");
        }
        ++accounted_records;
        if (withdrawn_flag) {
            ++records_withdrawn_count;
        } else {
            ++active_count;
            record_active_dimensions(rec, provider_counts, registries);
        }
    };

    for (std::size_t i = 0; i < base.records.size(); ++i) {
        const string& id = base_ids[i];
        if (removed_ids.contains(id)) {
            continue;
        }
        if (const auto changed_it = changed_by_id.find(id); changed_it != changed_by_id.end()) {
            account_record(changed_it->second, is_record_withdrawn(changed_it->second));
        } else if (withdrawn_ids.contains(id)) {
            Json marked = make_withdrawn_record(base.records[i], snapshot_id);
            account_record(marked, true);
            withdrawn_updates.emplace(id, std::move(marked));
        } else {
            const bool already_withdrawn = is_record_withdrawn(base.records[i]) || result_withdrawn_ids.contains(id);
            account_record(base.records[i], already_withdrawn);
        }
    }
    for (const auto& [_, rec] : added_by_id) {
        account_record(rec, is_record_withdrawn(rec));
    }

    Catalog result;
    result.root = base.root;
    result.manifest = base.manifest.is_object() ? base.manifest : Json::object();
    result.manifest["snapshot"] = snapshot_id;
    if (result.manifest.contains("snapshot_id") && result.manifest["snapshot_id"].is_string()) {
        result.manifest["snapshot_id"] = snapshot_id;
    }
    if (delta.contains("sources")) {
        result.manifest["sources"] = delta["sources"];
    }
    if (!result_withdrawn_ids.empty()) {
        Json withdrawn_list = Json::array();
        for (const string& id : result_withdrawn_ids) {
            withdrawn_list.push_back(id);
        }
        result.manifest["withdrawn"] = std::move(withdrawn_list);
    } else if (result.manifest.contains("withdrawn")) {
        result.manifest.erase("withdrawn");
    }

    result.coverage = base.coverage.is_object() ? base.coverage : Json::object();
    if (delta.contains("coverage")) {
        for (auto it = delta["coverage"].begin(); it != delta["coverage"].end(); ++it) {
            result.coverage[it.key()] = it.value();
        }
    }

    const std::size_t total_withdrawn_count = std::max(records_withdrawn_count, result_withdrawn_ids.size());
    Json providers_arr = Json::array();
    Json provider_counts_obj = Json::object();
    for (const auto& [provider, count] : provider_counts) {
        providers_arr.push_back(provider);
        provider_counts_obj[provider] = count;
    }
    Json registries_arr = Json::array();
    for (const string& registry : registries) {
        registries_arr.push_back(registry);
    }

    result.coverage["snapshot"] = snapshot_id;
    result.coverage["total_records"] = final_record_count;
    result.coverage["active_records"] = active_count;
    result.coverage["withdrawn_records"] = total_withdrawn_count;
    result.coverage["providers"] = std::move(providers_arr);
    result.coverage["provider_counts"] = std::move(provider_counts_obj);
    result.coverage["registries"] = std::move(registries_arr);
    result.coverage["delta"] = Json{
        {"added", added_by_id.size()},
        {"changed", changed_by_id.size()},
        {"removed", removed_ids.size()},
        {"withdrawn", withdrawn_ids.size()},
    };
    if (result.coverage.contains("records") && result.coverage["records"].is_number()) {
        result.coverage["records"] = final_record_count;
    }
    if (result.coverage.contains("count") && result.coverage["count"].is_number()) {
        result.coverage["count"] = final_record_count;
    }
    if (result.coverage.contains("active") && result.coverage["active"].is_number()) {
        result.coverage["active"] = active_count;
    }
    if (result.coverage.contains("withdrawn") && result.coverage["withdrawn"].is_number()) {
        result.coverage["withdrawn"] = total_withdrawn_count;
    }
    if (result.manifest.contains("coverage")) {
        result.manifest["coverage"] = result.coverage;
    }

    std::size_t manifest_bytes = 0;
    if (!measure_json_bounds(result.manifest, bounds.max_manifest_bytes, bounds.max_depth, manifest_bytes)) {
        cx::fail("catalog_bounds_exceeded", "updated manifest exceeds Bounds::max_manifest_bytes or max_depth");
    }
    std::size_t coverage_bytes = 0;
    if (!measure_json_bounds(result.coverage, bounds.max_total_bytes, bounds.max_depth, coverage_bytes)) {
        cx::fail("catalog_bounds_exceeded", "updated coverage exceeds Bounds::max_total_bytes or max_depth");
    }
    std::size_t total_bytes = projected_records_bytes;
    if (!add_bounded(total_bytes, manifest_bytes, bounds.max_total_bytes) ||
        !add_bounded(total_bytes, coverage_bytes, bounds.max_total_bytes)) {
        cx::fail("catalog_bounds_exceeded", "updated catalog exceeds Bounds::max_total_bytes");
    }

    result.records = Json::array();
    for (std::size_t i = 0; i < base.records.size(); ++i) {
        const string& id = base_ids[i];
        if (removed_ids.contains(id)) {
            continue;
        }
        if (const auto changed_it = changed_by_id.find(id); changed_it != changed_by_id.end()) {
            result.records.push_back(changed_it->second);
        } else if (const auto withdrawn_it = withdrawn_updates.find(id); withdrawn_it != withdrawn_updates.end()) {
            result.records.push_back(withdrawn_it->second);
        } else {
            result.records.push_back(base.records[i]);
        }
    }
    for (const auto& [_, rec] : added_by_id) {
        result.records.push_back(rec);
    }

    return result;
}

} // namespace cx::upstream_native
