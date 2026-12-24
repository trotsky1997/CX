// SPDX-License-Identifier: Apache-2.0
#include "catalog_union_delta.hpp"

#include <cctype>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::upstream_native {
namespace {

string trim_ascii(std::string_view input) {
    std::size_t begin = 0;
    while (begin < input.size() &&
           std::isspace(static_cast<unsigned char>(input[begin])) != 0) {
        ++begin;
    }
    std::size_t end = input.size();
    while (end > begin &&
           std::isspace(static_cast<unsigned char>(input[end - 1])) != 0) {
        --end;
    }
    return string(input.substr(begin, end - begin));
}

string ascii_lower(std::string_view input) {
    string out;
    out.reserve(input.size());
    for (unsigned char ch : input) {
        out.push_back(static_cast<char>(std::tolower(ch)));
    }
    return out;
}

[[maybe_unused]] string canonical_provider(std::string_view raw) {
    return ascii_lower(trim_ascii(raw));
}

[[maybe_unused]] string canonical_path_like(std::string_view raw, bool preserve_scheme_slash) {
    string out = ascii_lower(trim_ascii(raw));
    for (char& ch : out) {
        if (ch == '\\') {
            ch = '/';
        }
    }
    while (out.size() > 1 && out.back() == '/') {
        if (preserve_scheme_slash && out.size() >= 3 &&
            out[out.size() - 2] == '/' && out[out.size() - 3] == ':') {
            break;
        }
        out.pop_back();
    }
    return out;
}

string json_string(const Json& obj, const char* key) {
    if (obj.is_object() && obj.contains(key) && obj[key].is_string()) {
        return obj[key].get<string>();
    }
    return {};
}

bool json_bool(const Json& obj, const char* key, bool fallback) {
    if (obj.is_object() && obj.contains(key) && obj[key].is_boolean()) {
        return obj[key].get<bool>();
    }
    return fallback;
}

void append_unique_snapshot(std::vector<string>& target, const string& snapshot) {
    if (snapshot.empty()) {
        return;
    }
    for (const string& existing : target) {
        if (existing == snapshot) {
            return;
        }
    }
    target.push_back(snapshot);
}

string join_snapshots(const std::vector<string>& snapshots) {
    if (snapshots.empty()) {
        return {};
    }
    if (snapshots.size() == 1) {
        return snapshots.front();
    }
    string joined;
    for (std::size_t i = 0; i < snapshots.size(); ++i) {
        if (i > 0) {
            joined += ',';
        }
        joined += snapshots[i];
    }
    return joined;
}

Json to_json_array(const std::vector<string>& values) {
    Json arr = Json::array();
    for (const string& v : values) {
        arr.push_back(v);
    }
    return arr;
}

Json make_error_record(const char* side,
                       const CanonicalScopeKey& key,
                       const string& snapshot,
                       const Json& issue) {
    return Json{
        {"side", side},
        {"provider", key.provider},
        {"registry", key.registry},
        {"scope", key.scope},
        {"snapshot", snapshot},
        {"error", issue},
    };
}

struct MergedSourceGroup {
    CanonicalScopeKey key;
    bool present = false;
    bool complete = false;
    bool saw_any_source = false;
    bool all_sources_complete = true;
    std::map<string, Json> records_by_id;
    std::vector<string> snapshots;
    std::vector<Json> issues;
    std::vector<Json> error_entries;
    std::vector<Json> raw_coverages;
};

struct ViewGroups {
    std::map<CanonicalScopeKey, MergedSourceGroup> groups;
    std::vector<string> snapshots;
    std::vector<Json> unattributed_issues;
    std::vector<Json> unattributed_errors;
};

bool source_is_complete(const Json& coverage, const CanonicalScopeKey& key) {
    if (!coverage.is_object() || key.scope.empty()) {
        return false;
    }
    if (!coverage.contains("complete") || !coverage["complete"].is_boolean()) {
        return false;
    }
    if (!coverage["complete"].get<bool>()) {
        return false;
    }
    if (json_bool(coverage, "partial", false) ||
        json_bool(coverage, "incomplete", false) ||
        json_bool(coverage, "failed", false)) {
        return false;
    }
    return true;
}

void collect_coverage_failures(const char* side,
                               const CanonicalScopeKey& key,
                               const string& snapshot,
                               const Json& coverage,
                               std::vector<Json>& error_entries) {
    if (!coverage.is_object()) {
        return;
    }
    if (coverage.contains("failure") && coverage["failure"].is_string()) {
        const string& msg = coverage["failure"].get_ref<const string&>();
        if (!msg.empty()) {
            error_entries.push_back(make_error_record(
                side, key, snapshot,
                Json{{"code", "coverage_failure"}, {"message", msg}}));
        }
    }
    if (coverage.contains("error") &&
        (coverage["error"].is_string() || coverage["error"].is_object())) {
        if (!coverage["error"].is_string() ||
            !coverage["error"].get_ref<const string&>().empty()) {
            error_entries.push_back(
                make_error_record(side, key, snapshot, coverage["error"]));
        }
    }
}

void add_source_metadata(MergedSourceGroup& group,
                         const char* side,
                         const Json& coverage,
                         const string& snapshot,
                         const Json& issues,
                         bool attach_issues) {
    group.present = true;
    group.saw_any_source = true;
    group.all_sources_complete =
        group.all_sources_complete && source_is_complete(coverage, group.key);
    group.complete = group.saw_any_source && group.all_sources_complete;
    if (issues.is_array() && !issues.empty()) group.complete = group.all_sources_complete = false;

    append_unique_snapshot(group.snapshots, snapshot);
    if (coverage.is_object()) {
        group.raw_coverages.push_back(coverage);
    }
    if (attach_issues) {
        if (issues.is_array()) {
            for (const Json& issue : issues) {
                group.issues.push_back(issue);
                group.error_entries.push_back(
                    make_error_record(side, group.key, snapshot, issue));
            }
        }
        collect_coverage_failures(side, group.key, snapshot, coverage,
                                  group.error_entries);
    }
}

ViewGroups build_view_groups(const CollectionUnionView& view, const char* side) {
    ViewGroups out;
    append_unique_snapshot(out.snapshots, view.snapshot);

    if (view.issues.is_array()) {
        const CanonicalScopeKey empty_key;
        for (const Json& issue : view.issues) {
            out.unattributed_issues.push_back(issue);
            out.unattributed_errors.push_back(
                make_error_record(side, empty_key, view.snapshot, issue));
        }
    }

    for (const CollectionResult& result : view.sources) {
        const Json& coverage = result.coverage;
        const string cov_provider = json_string(coverage, "provider");
        const string cov_registry = json_string(coverage, "registry");
        const string cov_scope = json_string(coverage, "scope");
        const string snapshot = json_string(coverage, "snapshot");
        append_unique_snapshot(out.snapshots, snapshot);

        const bool has_cov_key =
            !cov_provider.empty() || !cov_registry.empty() || !cov_scope.empty();

        if (has_cov_key || !result.records.is_array() || result.records.empty()) {
            CanonicalScopeKey key =
                canonical_scope_key(cov_provider, cov_registry, cov_scope);
            MergedSourceGroup& group = out.groups[key];
            group.key = key;
            add_source_metadata(group, side, coverage, snapshot, result.issues,
                                true);
            if (result.records.is_array()) {
                for (const Json& record : result.records) {
                    if (record.is_object() && record.contains("id") &&
                        record["id"].is_string()) {
                        const auto id = record["id"].get<string>();
                        const auto previous = group.records_by_id.find(id);
                        if (previous != group.records_by_id.end() && previous->second != record) {
                            group.complete = group.all_sources_complete = false;
                            Json issue{{"code", "conflicting-record-id"}, {"id", id}, {"message", "one exact source scope supplies different records for one ID"}};
                            group.issues.push_back(issue); group.error_entries.push_back(make_error_record(side, key, snapshot, issue));
                        } else group.records_by_id.emplace(id, record);
                    }
                }
            }
            continue;
        }

        // Partition records by per-record provider/registry/scope when coverage
        // omitted all grouping fields.
        std::map<CanonicalScopeKey, std::vector<Json>> partitioned;
        for (const Json& record : result.records) {
            if (!record.is_object() || !record.contains("id") ||
                !record["id"].is_string()) {
                continue;
            }
            const auto coordinates = record.contains("identity") && record.at("identity").is_object() ? record.at("identity") : record;
            CanonicalScopeKey key = canonical_scope_key(
                json_string(coordinates, "provider"),
                json_string(coordinates, "registry"),
                json_string(record, "scope"));
            partitioned[key].push_back(record);
        }

        if (partitioned.empty()) {
            CanonicalScopeKey empty_key;
            MergedSourceGroup& group = out.groups[empty_key];
            group.key = empty_key;
            add_source_metadata(group, side, coverage, snapshot, result.issues,
                                true);
            continue;
        }

        const bool single_partition = partitioned.size() == 1;
        for (const auto& [key, recs] : partitioned) {
            MergedSourceGroup& group = out.groups[key];
            group.key = key;
            add_source_metadata(group, side, coverage, snapshot, result.issues,
                                single_partition);
            for (const Json& record : recs) {
                const auto id = record["id"].get<string>();
                const auto previous = group.records_by_id.find(id);
                if (previous != group.records_by_id.end() && previous->second != record) {
                    group.complete = group.all_sources_complete = false;
                    Json issue{{"code", "conflicting-record-id"}, {"id", id}, {"message", "one exact source scope supplies different records for one ID"}};
                    group.issues.push_back(issue); group.error_entries.push_back(make_error_record(side, key, snapshot, issue));
                } else group.records_by_id.emplace(id, record);
            }
        }
        if (!single_partition) {
            const CanonicalScopeKey empty_key;
            if (result.issues.is_array()) {
                for (const Json& issue : result.issues) {
                    out.unattributed_issues.push_back(issue);
                    out.unattributed_errors.push_back(
                        make_error_record(side, empty_key, snapshot, issue));
                }
            }
            collect_coverage_failures(side, empty_key, snapshot, coverage,
                                      out.unattributed_errors);
        }
    }

    return out;
}

CollectionResult to_collection_result(const MergedSourceGroup* group,
                                      const CanonicalScopeKey& key) {
    CollectionResult cr;
    cr.records = Json::array();
    cr.issues = Json::array();
    cr.coverage = Json::object();
    cr.coverage["provider"] = key.provider;
    cr.coverage["registry"] = key.registry;
    cr.coverage["scope"] = key.scope;

    if (group == nullptr || !group->present) {
        cr.coverage["complete"] = false;
        cr.coverage["snapshot"] = "";
        return cr;
    }

    for (const auto& entry : group->records_by_id) {
        cr.records.push_back(entry.second);
    }
    for (const Json& issue : group->issues) {
        cr.issues.push_back(issue);
    }
    cr.coverage["complete"] = group->complete;
    cr.coverage["snapshot"] = join_snapshots(group->snapshots);
    for (const auto& coverage : group->raw_coverages) {
        if (!coverage.contains("removed") || !coverage.at("removed").is_array()) continue;
        for (const auto& entry : coverage.at("removed")) cr.coverage["removed"].push_back(entry);
    }
    return cr;
}

Json merge_raw_coverages(const MergedSourceGroup* group) {
    if (group == nullptr || group->raw_coverages.empty()) {
        return Json::object();
    }
    if (group->raw_coverages.size() == 1) {
        return group->raw_coverages.front();
    }
    Json arr = Json::array();
    for (const Json& cov : group->raw_coverages) {
        arr.push_back(cov);
    }
    return arr;
}

string group_status(const MergedSourceGroup* prev_group,
                    const MergedSourceGroup* curr_group,
                    const Json& unchanged,
                    const Json& group_delta,
                    bool withdrawal_allowed) {
    if (prev_group == nullptr) {
        return "added_source";
    }
    if (curr_group == nullptr) {
        return "missing_current";
    }
    if (!withdrawal_allowed) {
        return "incomplete";
    }
    if (group_delta["added"].empty() && group_delta["changed"].empty() &&
        group_delta["withdrawn"].empty() && group_delta["removed"].empty() && !unchanged.empty()) {
        return "unchanged";
    }
    if (group_delta["added"].empty() && group_delta["changed"].empty() &&
        group_delta["withdrawn"].empty() && group_delta["removed"].empty() && unchanged.empty()) {
        return "empty";
    }
    return "changed";
}

} // namespace

string CanonicalScopeKey::label() const {
    return Json::array({provider, registry, scope}).dump();
}

CanonicalScopeKey canonical_scope_key(string provider, string registry, string scope) {
    CanonicalScopeKey key;
    key.provider = std::move(provider);
    key.registry = std::move(registry);
    key.scope = std::move(scope);
    return key;
}

CanonicalScopeKey canonical_scope_key(const CollectionResult& result) {
    return canonical_scope_key(json_string(result.coverage, "provider"),
                               json_string(result.coverage, "registry"),
                               json_string(result.coverage, "scope"));
}

Json catalog_union_delta(const std::vector<CollectionResult>& previous,
                         const std::vector<CollectionResult>& current) {
    CollectionUnionView prev_view;
    prev_view.sources = previous;
    CollectionUnionView curr_view;
    curr_view.sources = current;
    return catalog_union_delta(prev_view, curr_view);
}

Json catalog_union_delta(const CollectionUnionView& previous,
                         const CollectionUnionView& current) {
    const ViewGroups prev_groups = build_view_groups(previous, "previous");
    const ViewGroups curr_groups = build_view_groups(current, "current");

    std::set<CanonicalScopeKey> all_keys;
    for (const auto& entry : prev_groups.groups) {
        all_keys.insert(entry.first);
    }
    for (const auto& entry : curr_groups.groups) {
        all_keys.insert(entry.first);
    }

    Json delta = Json::object();
    delta["unchanged"] = Json::array();
    delta["added"] = Json::array();
    delta["changed"] = Json::array();
    delta["removed"] = Json::array();
    delta["withdrawn"] = Json::array();
    delta["groups"] = Json::array();
    delta["issues"] = Json::array();
    delta["errors"] = Json::array();

    for (const Json& issue : prev_groups.unattributed_issues) {
        delta["issues"].push_back(issue);
    }
    for (const Json& issue : curr_groups.unattributed_issues) {
        delta["issues"].push_back(issue);
    }
    for (const Json& err : prev_groups.unattributed_errors) {
        delta["errors"].push_back(err);
    }
    for (const Json& err : curr_groups.unattributed_errors) {
        delta["errors"].push_back(err);
    }

    Json missing_groups = Json::array();
    Json incomplete_groups = Json::array();
    bool all_groups_complete = true;
    bool prev_all_complete = true;
    bool curr_all_complete = true;

    for (const CanonicalScopeKey& key : all_keys) {
        const auto prev_it = prev_groups.groups.find(key);
        const auto curr_it = curr_groups.groups.find(key);
        const MergedSourceGroup* prev_group =
            prev_it != prev_groups.groups.end() ? &prev_it->second : nullptr;
        const MergedSourceGroup* curr_group =
            curr_it != curr_groups.groups.end() ? &curr_it->second : nullptr;

        const CollectionResult prev_cr = to_collection_result(prev_group, key);
        const CollectionResult curr_cr = to_collection_result(curr_group, key);
        Json group_delta = collection_delta(prev_cr, curr_cr);

        std::set<string> changed_ids;
        for (const Json& rec : group_delta["changed"]) {
            if (rec.is_object() && rec.contains("id") && rec["id"].is_string()) {
                changed_ids.insert(rec["id"].get<string>());
            }
        }

        Json group_unchanged = Json::array();
        if (prev_group != nullptr && curr_group != nullptr) {
            for (const auto& entry : curr_group->records_by_id) {
                if (prev_group->records_by_id.contains(entry.first) &&
                    !changed_ids.contains(entry.first)) {
                    group_unchanged.push_back(entry.second);
                }
            }
        }

        const bool prev_present = prev_group != nullptr && prev_group->present;
        const bool curr_present = curr_group != nullptr && curr_group->present;
        const bool prev_complete = prev_present && prev_group->complete;
        const bool curr_complete = curr_present && curr_group->complete;
        const bool withdrawal_allowed =
            prev_complete && curr_complete && !key.scope.empty();

        Json group_retained = Json::array();
        std::set<string> removed_ids;
        for (const auto& id : group_delta.at("removed")) {
            delta["removed"].push_back(id);
            removed_ids.insert(id.get<string>());
        }
        if (!withdrawal_allowed && prev_group != nullptr) {
            for (const auto& entry : prev_group->records_by_id) {
                if (removed_ids.contains(entry.first)) continue;
                if (curr_group == nullptr ||
                    !curr_group->records_by_id.contains(entry.first)) {
                    group_retained.push_back(entry.first);
                }
            }
        }

        if (prev_present && !curr_present) {
            missing_groups.push_back(key.label());
        }
        if (!prev_complete) {
            prev_all_complete = false;
        }
        if (!curr_complete) {
            curr_all_complete = false;
        }
        if (!withdrawal_allowed) {
            all_groups_complete = false;
            incomplete_groups.push_back(key.label());
        }

        for (const Json& rec : group_unchanged) {
            delta["unchanged"].push_back(rec);
        }
        for (const Json& rec : group_delta["added"]) {
            delta["added"].push_back(rec);
        }
        for (const Json& rec : group_delta["changed"]) {
            delta["changed"].push_back(rec);
        }
        for (const Json& id : group_delta["withdrawn"]) {
            delta["withdrawn"].push_back(id);
        }

        Json group_issues = Json::array();
        Json prev_issues = Json::array();
        Json curr_issues = Json::array();
        Json group_errors = Json::array();
        if (prev_group != nullptr) {
            for (const Json& issue : prev_group->issues) {
                prev_issues.push_back(issue);
                group_issues.push_back(issue);
                delta["issues"].push_back(issue);
            }
            for (const Json& err : prev_group->error_entries) {
                group_errors.push_back(err);
                delta["errors"].push_back(err);
            }
        }
        if (curr_group != nullptr) {
            for (const Json& issue : curr_group->issues) {
                curr_issues.push_back(issue);
                group_issues.push_back(issue);
                delta["issues"].push_back(issue);
            }
            for (const Json& err : curr_group->error_entries) {
                group_errors.push_back(err);
                delta["errors"].push_back(err);
            }
        }

        const std::vector<string> empty_snaps;
        const std::vector<string>& prev_snaps =
            prev_group != nullptr ? prev_group->snapshots : empty_snaps;
        const std::vector<string>& curr_snaps =
            curr_group != nullptr ? curr_group->snapshots : empty_snaps;

        Json entry = Json::object();
        entry["key"] = key.label();
        entry["provider"] = key.provider;
        entry["registry"] = key.registry;
        entry["scope"] = key.scope;
        entry["status"] = group_status(prev_group, curr_group, group_unchanged,
                                       group_delta, withdrawal_allowed);
        entry["unchanged"] = group_unchanged;
        entry["added"] = group_delta["added"];
        entry["changed"] = group_delta["changed"];
        entry["removed"] = group_delta["removed"];
        entry["withdrawn"] = group_delta["withdrawn"];
        entry["retained"] = group_retained;
        entry["sources"] = Json{
            {"previous_snapshot", join_snapshots(prev_snaps)},
            {"current_snapshot", join_snapshots(curr_snaps)},
            {"previous_snapshots", to_json_array(prev_snaps)},
            {"current_snapshots", to_json_array(curr_snaps)},
        };
        entry["coverage"] = Json{
            {"provider", key.provider},
            {"registry", key.registry},
            {"scope", key.scope},
            {"previous_present", prev_present},
            {"current_present", curr_present},
            {"previous_complete", prev_complete},
            {"current_complete", curr_complete},
            {"withdrawal_allowed", withdrawal_allowed},
            {"previous_snapshot", join_snapshots(prev_snaps)},
            {"snapshot", join_snapshots(curr_snaps)},
            {"previous_snapshots", to_json_array(prev_snaps)},
            {"current_snapshots", to_json_array(curr_snaps)},
            {"previous", merge_raw_coverages(prev_group)},
            {"current", merge_raw_coverages(curr_group)},
        };
        entry["previous_issues"] = prev_issues;
        entry["current_issues"] = curr_issues;
        entry["issues"] = group_issues;
        entry["errors"] = group_errors;
        delta["groups"].push_back(std::move(entry));
    }

    const string top_prev_snapshot =
        !previous.snapshot.empty()
            ? previous.snapshot
            : (prev_groups.snapshots.size() == 1 ? prev_groups.snapshots.front()
                                                 : string{});
    const string top_curr_snapshot =
        !current.snapshot.empty()
            ? current.snapshot
            : (curr_groups.snapshots.size() == 1 ? curr_groups.snapshots.front()
                                                 : string{});

    delta["sources"] = Json{
        {"previous_snapshot", top_prev_snapshot},
        {"current_snapshot", top_curr_snapshot},
        {"previous_snapshots", to_json_array(prev_groups.snapshots)},
        {"current_snapshots", to_json_array(curr_groups.snapshots)},
    };
    delta["coverage"] = Json{
        {"previous_snapshot", top_prev_snapshot},
        {"snapshot", top_curr_snapshot},
        {"previous_snapshots", to_json_array(prev_groups.snapshots)},
        {"current_snapshots", to_json_array(curr_groups.snapshots)},
        {"group_count", all_keys.size()},
        {"previous_group_count", prev_groups.groups.size()},
        {"current_group_count", curr_groups.groups.size()},
        {"complete", all_groups_complete},
        {"partial", !all_groups_complete},
        {"previous_complete", prev_all_complete},
        {"current_complete", curr_all_complete},
        {"missing_groups", missing_groups},
        {"incomplete_groups", incomplete_groups},
        {"counts", Json{
            {"unchanged", delta["unchanged"].size()},
            {"added", delta["added"].size()},
            {"changed", delta["changed"].size()},
            {"withdrawn", delta["withdrawn"].size()},
            {"removed", delta["removed"].size()},
        }},
    };

    return delta;
}

} // namespace cx::upstream_native
