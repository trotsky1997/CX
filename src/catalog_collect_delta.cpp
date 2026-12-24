// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect_delta.hpp"

#include <map>
#include <set>
#include <string>
#include <utility>

namespace cx::upstream_native {
namespace {

std::map<string, Json> records_by_id(const CollectionResult& result) {
    std::map<string, Json> records;
    if (!result.records.is_array()) {
        return records;
    }
    for (const Json& record : result.records) {
        if (record.is_object() && record.contains("id") && record["id"].is_string()) {
            records.emplace(record["id"].get<string>(), record);
        }
    }
    return records;
}

string snapshot_label(const CollectionResult& result) {
    if (result.coverage.is_object() && result.coverage.contains("snapshot") && result.coverage["snapshot"].is_string()) {
        return result.coverage["snapshot"].get<string>();
    }
    return {};
}

bool same_scope(const CollectionResult& previous, const CollectionResult& current) {
    const Json& before = previous.coverage;
    const Json& after = current.coverage;
    if (!before.is_object() || !after.is_object() ||
        !before.contains("scope") || !after.contains("scope") ||
        !before["scope"].is_string() || !after["scope"].is_string() ||
        before["scope"].get_ref<const string&>().empty() || before["scope"] != after["scope"]) {
        return false;
    }
    for (const char* key : {"provider", "registry"}) {
        if (before.contains(key) != after.contains(key)) return false;
        if (before.contains(key) && (!before[key].is_string() || !after[key].is_string() || before[key] != after[key])) {
            return false;
        }
    }
    return true;
}

bool comparable_complete_scope(const CollectionResult& previous, const CollectionResult& current) {
    if (!same_scope(previous, current)) return false;
    const Json& before = previous.coverage;
    const Json& after = current.coverage;
    return before.contains("complete") && after.contains("complete") &&
           before["complete"].is_boolean() && after["complete"].is_boolean() &&
           before["complete"].get<bool>() && after["complete"].get<bool>();
}

using FileIdentity = std::pair<string, string>;

bool file_identity(const Json& value, FileIdentity& key) {
    if (!value.is_object() || !value.contains("subdir") || !value.contains("filename") ||
        !value["subdir"].is_string() || !value["filename"].is_string()) return false;
    key = {value["subdir"].get<string>(), value["filename"].get<string>()};
    return !key.first.empty() && !key.second.empty();
}

bool record_file_identity(const Json& record, FileIdentity& key) {
    return record.is_object() && record.contains("identity") && record["identity"].is_object() &&
           record["identity"].contains("revision") && file_identity(record["identity"]["revision"], key);
}

} // namespace

Json collection_delta(const CollectionResult& previous, const CollectionResult& current) {
    const std::map<string, Json> old_records = records_by_id(previous);
    const std::map<string, Json> new_records = records_by_id(current);
    const bool may_withdraw = comparable_complete_scope(previous, current);

    Json delta = Json::object();
    delta["added"] = Json::array();
    delta["changed"] = Json::array();
    delta["removed"] = Json::array();
    delta["withdrawn"] = Json::array();

    for (const auto& [id, record] : new_records) {
        const auto old = old_records.find(id);
        if (old == old_records.end()) {
            delta["added"].push_back(record);
        } else {
            Json left = old->second, right = record;
            if (left.contains("observed") && left["observed"].is_object()) left["observed"].erase("snapshot");
            if (right.contains("observed") && right["observed"].is_object()) right["observed"].erase("snapshot");
            if (left != right) delta["changed"].push_back(record);
        }
    }

    // Explicit removals remain meaningful for partial indexes. Missing records
    // alone provide no such evidence.
    std::set<FileIdentity> removed_files;
    if (same_scope(previous, current) && current.coverage.contains("removed") &&
        current.coverage["removed"].is_array()) {
        for (const Json& entry : current.coverage["removed"]) {
            FileIdentity key;
            if (file_identity(entry, key)) removed_files.insert(key);
        }
    }
    std::set<FileIdentity> present_files;
    if (!removed_files.empty()) {
        for (const auto& [id, record] : new_records) {
            FileIdentity key;
            if (record_file_identity(record, key)) present_files.insert(key);
        }
    }
    for (const auto& [id, record] : old_records) {
        if (new_records.contains(id)) continue;
        FileIdentity key;
        if (record_file_identity(record, key) && removed_files.contains(key) && !present_files.contains(key)) {
            delta["removed"].push_back(id);
        } else if (may_withdraw) {
            delta["withdrawn"].push_back(id);
        }
    }

    const string old_snapshot = snapshot_label(previous);
    const string new_snapshot = snapshot_label(current);
    delta["sources"] = Json{
        {"previous_snapshot", old_snapshot},
        {"current_snapshot", new_snapshot},
    };
    if (current.coverage.is_object()) {
        delta["coverage"] = current.coverage;
    } else {
        delta["coverage"] = Json::object();
    }
    delta["coverage"]["previous_snapshot"] = old_snapshot;
    delta["coverage"]["snapshot"] = new_snapshot;
    return delta;
}

} // namespace cx::upstream_native
