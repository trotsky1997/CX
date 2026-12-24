// SPDX-License-Identifier: Apache-2.0
#include "catalog_flow_dispatch.hpp"
#include "catalog_collect.hpp"
#include "catalog_collect_delta.hpp"
#include "catalog_aliases.hpp"
#include "catalog_shard_plan.hpp"
#include "catalog_facets.hpp"
#include "catalog_transitive.hpp"
#include "catalog_reverse_dependencies.hpp"
#include "catalog_suggestions.hpp"
#include "catalog_timeline.hpp"
#include "catalog_page.hpp"
#include "catalog_provider_summary.hpp"
#include "catalog_local_export.hpp"
#include "catalog_package_completion.hpp"
#include "catalog_read_detail.hpp"
#include "catalog_offline_inputs.hpp"
#include "catalog_resume_page.hpp"
#include "catalog_snapshot_delta_state.hpp"
#include "catalog_local_publication.hpp"
#include "catalog_compressed_plan.hpp"
#include "catalog_publication_sync.hpp"
#include "catalog_collection_bundle.hpp"
#include "catalog_collection_resume_bundle.hpp"
#include "catalog_union_delta.hpp"
#include <algorithm>
#include <cctype>
#include <limits>
#include <map>
#include <stdexcept>
namespace cx::upstream_native {
namespace {
Json document(const Path &file, std::size_t maximum = 128u * 1024 * 1024) {
    if (!fs::is_regular_file(file) || fs::is_symlink(file) || fs::file_size(file) > maximum)
        fail("catalog_document", "expected a bounded ordinary JSON file: " + u8(file));
    auto value = Json::parse(read(file), nullptr, false);
    if (value.is_discarded()) fail("catalog_document", "invalid JSON: " + u8(file));
    return value;
}
string required(const Json &request, const char *field) {
    if (!request.contains(field) || !request.at(field).is_string() ||
        request.at(field).get_ref<const string &>().empty())
        fail("catalog_request", string("catalog operation requires ") + field);
    return request.at(field).get<string>();
}
std::vector<Catalog> inputs(const Json &request) {
    std::vector<Catalog> result;
    if (request.contains("catalogs")) {
        const auto &paths = request.at("catalogs");
        if (!paths.is_array() || paths.size() > 256)
            fail("catalog_request", "catalogs must contain at most 256 local paths");
        for (const auto &entry : paths) {
            if (!entry.is_string()) fail("catalog_request", "catalog paths must be strings");
            result.push_back(load_catalog_input(path(entry.get<string>())));
        }
    }
    if (result.empty() && request.contains("store") && request.at("store").is_string() &&
        !request.at("store").get_ref<const string &>().empty())
        for (const auto &entry : stored_catalogs(path(request.at("store").get<string>())))
            result.push_back(load_catalog_input(entry));
    if (result.empty()) fail("catalog_input_required", "provide --catalog or a nonempty --store");
    return result;
}
Catalog single_input(const Json &request) {
    auto catalogs = inputs(request);
    if (catalogs.size() != 1) fail("catalog_input_required", "this operation requires exactly one catalog");
    return std::move(catalogs.front());
}
Query query(const Json &request) {
    Query q;
    q.operation = request.value("queryOperation", string("search"));
    q.text = request.value("text", string{});
    q.name = request.value("name", string{});
    q.provider = request.value("provider", string{});
    q.registry = request.value("registry", string{});
    q.version = request.value("version", string{});
    q.id = request.value("id", string{});
    q.role = request.value("role", string{});
    q.include_package = request.value("includePackage", false);
    const auto limit = request.value("limit", std::int64_t(25));
    if (limit < 0 || limit > 1000000) fail("catalog_request", "limit must be between 0 and 1000000");
    q.limit = limit ? static_cast<std::size_t>(limit) : std::numeric_limits<std::size_t>::max();
    return q;
}
Json view(const Catalog &catalog) {
    return {{"format", "cx-catalog-view/1"}, {"manifest", catalog.manifest},
            {"coverage", catalog.coverage}, {"records", catalog.records}, {"issues", catalog.issues},
            {"materialized", false}, {"consumptionAllowed", false}};
}
CollectionUnionView union_input(const Catalog& catalog) {
    CollectionUnionView result; result.snapshot = catalog.manifest.value("snapshotId", string{});
    std::map<string, std::size_t> source_ids;
    if (catalog.manifest.contains("sources") && catalog.manifest.at("sources").is_array())
        for (const auto& source : catalog.manifest.at("sources")) {
            if (!source.is_object() || !source.contains("id") || !source.at("id").is_string()) fail("catalog_union_source", "union sources require explicit IDs");
            const auto id = source.at("id").get<string>();
            if (!source_ids.emplace(id, result.sources.size()).second) fail("catalog_union_source", "union source IDs must be unique");
            CollectionResult item; item.coverage = source.value("coverage", Json::object());
            if (!item.coverage.is_object()) fail("catalog_union_source", "source coverage must be an object");
            for (const char* field : {"provider", "registry"}) if (!item.coverage.contains(field) && source.contains(field)) item.coverage[field] = source.at(field);
            if (!item.coverage.contains("snapshot") && source.contains("snapshot")) {
                const auto& snapshot = source.at("snapshot");
                if (snapshot.is_string()) item.coverage["snapshot"] = snapshot;
                else if (snapshot.is_object() && snapshot.contains("identity")) item.coverage["snapshot"] = snapshot.at("identity");
            }
            if (source.value("status", string{}) == "failed") { item.coverage["failed"] = true; item.coverage["complete"] = false; }
            result.sources.push_back(std::move(item));
        }
    for (const auto& record : catalog.records) {
        std::set<std::size_t> owners;
        if (record.contains("sourceIds") && record.at("sourceIds").is_array()) for (const auto& id : record.at("sourceIds")) {
            if (id.is_string()) if (const auto found = source_ids.find(id.get<string>()); found != source_ids.end()) owners.insert(found->second);
        }
        else if (record.contains("identity") && record.at("identity").is_object()) {
            const auto& identity = record.at("identity");
            for (std::size_t i = 0; i < result.sources.size(); ++i) if (result.sources[i].coverage.value("provider", string{}) == identity.value("provider", string{}) &&
                result.sources[i].coverage.value("registry", string{}) == identity.value("registry", string{})) owners.insert(i);
            if (owners.size() != 1) owners.clear();
        }
        if (owners.empty()) {
            CollectionResult orphan; orphan.records.push_back(record); orphan.coverage = {{"scope", ""}, {"complete", false}, {"snapshot", result.snapshot}};
            if (record.contains("identity") && record.at("identity").is_object()) for (const char* field : {"provider", "registry"})
                if (record.at("identity").contains(field)) orphan.coverage[field] = record.at("identity").at(field);
            orphan.issues.push_back({{"code", "unbound-record-source"}, {"id", record.value("id", string{})}});
            result.sources.push_back(std::move(orphan));
        } else for (const auto owner : owners) result.sources[owner].records.push_back(record);
    }
    for (const auto& issue : catalog.issues) {
        const auto id = issue.is_object() ? issue.value("source", string{}) : string{};
        if (const auto owner = source_ids.find(id); owner != source_ids.end()) result.sources[owner->second].issues.push_back(issue);
        else if (result.sources.size() == 1) result.sources[0].issues.push_back(issue);
        else result.issues.push_back(issue);
    }
    return result;
}

std::size_t bounded_size(const Json& request, const char* key, std::size_t fallback,
                         std::size_t minimum, std::size_t maximum) {
    if (!request.contains(key)) return fallback;
    const auto& value = request.at(key);
    if (!value.is_number_integer() || value < minimum || value > maximum)
        fail("catalog_request", string(key) + " must be an integer between " +
             std::to_string(minimum) + " and " + std::to_string(maximum));
    return value.get<std::size_t>();
}

std::optional<CatalogPageCursor> page_cursor(const Json& request) {
    Json value = request.value("cursor", Json(nullptr));
    if (request.contains("cursorFile")) {
        if (request.contains("cursor")) fail("catalog_request", "provide cursor or cursorFile, not both");
        value = document(path(required(request, "cursorFile")), 8u * 1024 * 1024);
        if (value.is_object() && value.contains("nextCursor")) {
            if (value.at("nextCursor").is_null()) fail("catalog_request", "cursorFile has no next page");
            value = value.at("nextCursor");
        }
    }
    if (value.is_null()) return std::nullopt;
    if (!value.is_object()) fail("catalog_request", "cursor must be the returned nextCursor object");
    const auto text = [&](const char* key) {
        if (!value.contains(key) || !value.at(key).is_string())
            fail("catalog_request", string("cursor requires string ") + key);
        return value.at(key).get<string>();
    };
    CatalogPageCursor cursor;
    cursor.provider = text("provider");
    cursor.registry = text("registry");
    cursor.native_id = text("nativeId");
    if (!value.contains("catalogIndex") || !value.contains("recordIndex"))
        fail("catalog_request", "cursor requires catalogIndex and recordIndex");
    cursor.catalog_index = bounded_size(value, "catalogIndex", 0, 0, std::numeric_limits<std::size_t>::max());
    cursor.record_index = bounded_size(value, "recordIndex", 0, 0, Bounds{}.max_records);
    cursor.snapshot_identity = text("snapshotIdentity");
    cursor.query_identity = text("queryIdentity");
    return cursor;
}

Json shard_export(const Catalog& catalog, const Json& request) {
    const bool observations = catalog.manifest.value("format", string{}) == "cx-catalog-observation-shards/1";
    if (request.contains("destination")) for (const auto& record : catalog.records) {
        catalog_read_detail::json_depth(record, 0, Bounds{}.max_depth);
        if (observations) catalog_read_detail::observation_record_shape(record); else catalog_read_detail::record_shape(record);
    }
    ShardPlanOptions options;
    options.observation_records = observations;
    options.max_records_per_shard = bounded_size(request, "maxRecordsPerShard",
        options.max_records_per_shard, 1, Bounds{}.max_records);
    options.max_uncompressed_shard_bytes = bounded_size(request, "maxUncompressedShardBytes",
        options.max_uncompressed_shard_bytes, 1, Bounds{}.max_shard_bytes);
    if (request.contains("indexRecordIds") && !request.at("indexRecordIds").is_boolean()) fail("catalog_request", "indexRecordIds must be boolean");
    options.index_record_ids = request.value("indexRecordIds", false);
    options.max_indexed_record_ids = bounded_size(request, "maxIndexedRecordIds", options.max_indexed_record_ids, 1, 100000);
    CatalogShardPlan plan;
    try { plan = plan_catalog_shards(catalog, options); }
    catch (const std::invalid_argument& error) { fail("catalog_shards", error.what()); }
    catch (const std::length_error& error) { fail("catalog_shards_bounds", error.what()); }
    const auto compression = request.value("compression", string("none"));
    if (compression == "gzip") {
        if (!observations) fail("catalog_shards_compression", "gzip planning is explicit metadata-only observation publication");
        CompressedShardPlanOptions encoded; encoded.require_smaller_output = false; encoded.fallback_to_uncompressed = false;
        plan = compress_catalog_shard_plan(plan, encoded);
    } else if (compression != "none") fail("catalog_shards_compression", "use none or gzip");
    Json files = Json::object();
    for (const auto& [name, bytes] : plan.files) {
        if (name.ends_with(".gz")) files[name] = {{"encoding", "binary-gzip"}, {"storedBytes", bytes.size()}, {"recomputeFromInput", true}};
        else files[name] = bytes;
    }
    Json report{{"format", "cx-catalog-shard-plan/1"}, {"files", std::move(files)},
        {"written", false}, {"consumptionAllowed", false}};
    if (request.contains("destination")) {
        const auto destination = fs::absolute(path(required(request, "destination"))).lexically_normal();
        if (fs::is_symlink(destination) || (fs::exists(destination) && !fs::is_directory(destination)))
            fail("catalog_shards_destination", "destination must be an ordinary local directory");
        if (fs::is_directory(destination) && !fs::is_empty(destination) && !request.value("replace", false))
            fail("catalog_shards_destination", "nonempty destination requires explicit --replace");
        fs::create_directories(destination);
        const auto write_entry = [&](const string& name, const string& bytes) {
            const auto file = local(destination, name, "catalog shard output");
            fs::create_directories(file.parent_path());
            write(file, bytes);
        };
        // Publish the manifest only after its complete shard payloads exist.
        for (const auto& [name, bytes] : plan.files)
            if (name != "catalog.json") write_entry(name, bytes);
        write_entry("catalog.json", plan.files.at("catalog.json"));
        report["destination"] = u8(destination);
        report["written"] = true;
    }
    return report;
}
}
Catalog load_catalog_input(const Path &input, const Bounds &bounds) {
    const auto selected = select_catalog_publication(input, {}, bounds);
    if (!selected.publication.is_null()) return load_catalog_input(selected.path, bounds);
    if (fs::is_directory(input)) {
        if (fs::is_regular_file(input / "manifest.json")) return load_catalog(input, bounds);
        if (fs::is_regular_file(input / "index.json")) return native_index_catalog(input, bounds);
        return load_catalog(input, bounds);
    }
    if (!fs::is_regular_file(input)) fail("catalog_input_required", "catalog path does not exist: " + u8(input));
    const auto value = document(input, bounds.max_total_bytes);
    if (value.is_object() && (value.value("format", string{}) == "cx-index/1" ||
                             (input.filename() == "index.json" && value.contains("packages"))))
        return native_index_catalog(input, bounds);
    if (!value.is_object() || value.value("format", string{}) != "cx-catalog-view/1" ||
        !value.contains("manifest") || !value.at("manifest").is_object() ||
        !value.contains("records") || !value.at("records").is_array() ||
        value.at("records").size() > bounds.max_records)
        fail("catalog_document", "expected a native index, catalog directory or cx-catalog-view/1");
    Catalog result;
    result.root = fs::absolute(input).parent_path();
    result.manifest = value.at("manifest");
    result.manifest["viewOnly"] = true;
    result.records = value.at("records");
    result.coverage = value.value("coverage", Json::object());
    result.issues = value.value("issues", result.manifest.value("collectionIssues", Json::array()));
    if (!result.issues.is_array()) fail("catalog_document", "collection issues must be an array");
    return result;
}
std::vector<Catalog> catalog_inputs(const Options &options) {
    return inputs({{"catalogs", options.catalog_inputs}, {"store", options.catalog_store}});
}
std::vector<Path> catalog_input_paths(const Options& options) {
    std::vector<Path> paths;
    for (const auto& input : options.catalog_inputs) paths.push_back(path(input));
    if (paths.empty() && !options.catalog_store.empty()) paths = stored_catalogs(path(options.catalog_store));
    if (paths.empty()) fail("catalog_input_required", "provide --catalog or a nonempty --store");
    return paths;
}
bool is_catalog_flow(const string &operation) {
    return operation == "sync" || operation == "index" || operation == "index-update" || operation == "aliases" || operation == "alias-query" || operation == "query-index" ||
           operation == "publish" || operation == "publish-local" || operation == "publication-info" || operation == "sync-local" || operation == "collect-bundle" || operation == "union-delta" || operation == "update" || operation == "pipeline" ||
           operation == "candidates" || operation == "native-index" || operation == "collect" || operation == "collection-delta" ||
           operation == "shards" || operation == "facets" || operation == "transitive" || operation == "timeline" || operation == "page" || operation == "reverse-dependencies" || operation == "suggestions" ||
           operation == "provider-summary" || operation == "local-export" || operation == "complete" || operation == "offline-plan" || operation == "resume-page" || operation == "snapshot-delta";
}
Json dispatch_catalog_flow(const string &operation, const Json &request) {
    if (!request.is_object()) fail("catalog_request", "catalog request must be an object");
    if (operation == "collect-bundle") {
        if(request.contains("pages") || request.contains("checkpoint")) return collect_catalog_resume_bundle(request);
        return collect_catalog_snapshot_bundle(request);
    }
    if (operation == "sync-local") return sync_catalog_publication(path(required(request, "source")), path(required(request, "destination")), request.value("snapshot", string{}));
    if (operation == "union-delta") {
        std::vector<Catalog> catalogs;
        if (request.contains("before") || request.contains("after")) {
            for (const char* side : {"before", "after"}) {
                if (!request.contains(side) || !request.at(side).is_object()) fail("catalog_union_input", "provide both before and after local catalog selections");
                const auto& binding = request.at(side);
                const auto selected = select_catalog_publication(path(required(binding, "catalog")), binding.value("snapshot", string{}));
                auto catalog = load_catalog_input(selected.path);
                if (binding.contains("snapshot") && catalog.manifest.value("snapshotId", string{}) != binding.at("snapshot").get<string>())
                    fail("catalog_union_snapshot", "union input does not declare its requested snapshot");
                catalogs.push_back(std::move(catalog));
            }
        } else catalogs = inputs(request);
        if (catalogs.size() != 2) fail("catalog_union_input", "union-delta requires two ordered local views/publications");
        auto delta = catalog_union_delta(union_input(catalogs[0]), union_input(catalogs[1]));
        delta["format"] = "cx-catalog-union-delta/1"; delta["consumptionAllowed"] = false;
        delta["ok"] = delta.value("errors", Json::array()).empty(); return delta;
    }
    if (operation == "publish-local" || operation == "publication-info") {
        std::vector<Path> paths;
        if (request.contains("catalogs")) {
            if (!request.at("catalogs").is_array() || request.at("catalogs").size() > 256) fail("catalog_request", "catalogs requires at most 256 local paths");
            for (const auto& input : request.at("catalogs")) {
                if (!input.is_string()) fail("catalog_request", "catalog paths must be strings");
                paths.push_back(path(input.get<string>()));
            }
        }
        if (paths.empty() && request.contains("store")) paths = stored_catalogs(path(required(request, "store")));
        if (operation == "publication-info") {
            if (paths.size() != 1) fail("catalog_input_required", "publication-info requires one local publication root");
            return catalog_publication_info(paths.front(), request.value("snapshot", string{}));
        }
        ShardPlanOptions options;
        options.max_records_per_shard = bounded_size(request, "maxRecordsPerShard", options.max_records_per_shard, 1, Bounds{}.max_records);
        options.max_uncompressed_shard_bytes = bounded_size(request, "maxUncompressedShardBytes", options.max_uncompressed_shard_bytes, 1, Bounds{}.max_shard_bytes);
        if (request.contains("indexRecordIds") && !request.at("indexRecordIds").is_boolean()) fail("catalog_request", "indexRecordIds must be boolean");
        options.index_record_ids = request.value("indexRecordIds", true);
        options.max_indexed_record_ids = bounded_size(request, "maxIndexedRecordIds", options.max_indexed_record_ids, 1, 100000);
        return publish_catalog_local(paths, path(required(request, "destination")), required(request, "snapshot"), options, {}, request.value("compression", string("none")));
    }
    if (operation == "snapshot-delta") {
        const auto current = single_input(request);
        const auto state_file = fs::absolute(path(required(request, "state"))).lexically_normal();
        const auto destination = fs::absolute(path(required(request, "destination"))).lexically_normal();
        if (state_file == destination) fail("catalog_snapshot_destination", "state and delta must use separate local files");
        for (const auto& file : {state_file, destination}) {
            const auto spelling = u8(file);
            if (spelling.find("://") != string::npos || spelling.starts_with("//") || spelling.starts_with("\\\\") || fs::is_symlink(file) || (fs::exists(file) && !fs::is_regular_file(file)))
                fail("catalog_snapshot_destination", "state and delta destinations must be ordinary local files");
            if (request.contains("catalogs")) for (const auto& input : request.at("catalogs")) {
                const auto source = fs::weakly_canonical(path(input.get<string>()));
                const auto output = fs::weakly_canonical(file);
                std::error_code error;
                if (source == output || (fs::exists(file) && fs::equivalent(source, file, error)) || (fs::is_directory(source) && inside(source, output)))
                    fail("catalog_snapshot_destination", "snapshot delta destinations must be outside their catalog input paths");
            }
        }
        SnapshotDeltaOptions selected;
        selected.provider = required(request, "provider"); selected.registry = required(request, "registry"); selected.scope = required(request, "scope");
        if (request.contains("snapshot")) selected.snapshot = required(request, "snapshot");
        else if (current.coverage.contains("snapshot") && current.coverage.at("snapshot").is_string()) selected.snapshot = current.coverage.at("snapshot").get<string>();
        else if (current.manifest.contains("snapshotId") && current.manifest.at("snapshotId").is_string()) selected.snapshot = current.manifest.at("snapshotId").get<string>();
        for (const auto* flag : {"failed", "replace"}) if (request.contains(flag) && !request.at(flag).is_boolean()) fail("catalog_request", string(flag) + " must be boolean");
        selected.failed = request.value("failed", false); selected.failure = request.value("failure", string{});
        const auto state = fs::exists(state_file) ? document(state_file, Bounds{}.max_total_bytes) : Json::object();
        auto transition = snapshot_delta_transition(state, CollectionResult{current.records, current.coverage, Json::array()}, selected);
        const auto serialized_state = transition.state.dump(2) + "\n";
        if (serialized_state.size() > Bounds{}.max_total_bytes) fail("catalog_snapshot_state", "retained snapshot state exceeds its byte budget");
        if (fs::exists(destination) && !request.value("replace", false)) fail("catalog_snapshot_destination", "delta output exists; explicit replacement is required");
        fs::create_directories(destination.parent_path());
        write(destination, transition.delta.dump(2) + "\n");
        fs::create_directories(state_file.parent_path()); write(state_file, serialized_state);
        transition.delta["snapshotState"] = {{"file", u8(state_file)}, {"updated", true}, {"scopes", transition.state.at("scopes").size()}};
        return transition.delta;
    }
    if (operation == "resume-page") {
        std::vector<Path> paths;
        if (request.contains("catalogs")) {
            if (!request.at("catalogs").is_array() || request.at("catalogs").size() > 256) fail("catalog_request", "catalogs must contain at most 256 local paths");
            for (const auto& value : request.at("catalogs")) {
                if (!value.is_string()) fail("catalog_request", "catalog paths must be strings");
                paths.push_back(path(value.get<string>()));
            }
        }
        if (paths.empty() && request.contains("store")) paths = stored_catalogs(path(required(request, "store")));
        CatalogResumePageOptions selected;
        selected.query = query(request); selected.state = path(required(request, "state")); selected.destination = path(required(request, "destination"));
        for (const auto* flag : {"replace", "reset"}) if (request.contains(flag) && !request.at(flag).is_boolean()) fail("catalog_request", string(flag) + " must be boolean");
        selected.replace = request.value("replace", false); selected.reset = request.value("reset", false);
        if (request.contains("snapshot")) selected.snapshot = required(request, "snapshot");
        return catalog_resume_page(paths, selected);
    }
    if (operation == "offline-plan") {
        std::vector<Path> paths;
        if (request.contains("catalogs")) {
            if (!request.at("catalogs").is_array() || request.at("catalogs").size() > 256) fail("catalog_request", "catalogs must contain at most 256 explicit directories");
            for (const auto& entry : request.at("catalogs")) {
                if (!entry.is_string()) fail("catalog_request", "catalog paths must be strings");
                paths.push_back(path(entry.get<string>()));
            }
        }
        if (paths.empty() && request.contains("store")) paths = stored_catalogs(path(required(request, "store")));
        if (paths.empty()) fail("catalog_input_required", "offline-plan requires --catalog <shard directory>");
        OfflineCatalogSelection selected;
        if (request.contains("provider")) selected.provider = required(request, "provider");
        if (request.contains("id")) selected.coordinate = required(request, "id");
        Json plans = Json::array(); bool complete = true;
        for (const auto& path : paths) {
            auto plan = offline_catalog_query_plan(path, selected, {}, request.value("snapshot", string{}));
            complete = complete && plan.at("complete").get<bool>(); plans.push_back(std::move(plan));
        }
        return {{"format", "cx-catalog-offline-plans/1"}, {"ok", complete}, {"complete", complete}, {"plans", plans}, {"consumptionAllowed", false}};
    }
    if (operation == "complete") {
        CatalogCompletionBounds bounds;
        bounds.max_records = bounded_size(request, "maxRecords", bounds.max_records, 1, 5000000);
        bounds.max_items = bounded_size(request, "maxItems", bounds.max_items, 1, 100000);
        return complete_catalog_packages(inputs(request), query(request), bounds);
    }
    if (operation == "provider-summary") {
        const auto catalogs = inputs(request);
        CatalogProviderSummaryBounds bounds;
        bounds.max_records = bounded_size(request, "maxRecords", bounds.max_records, 1, 5000000);
        auto selection = query(request); selection.operation = "search"; selection.include_package = true;
        selection.limit = bounds.max_records + 1;
        const auto matches = query_catalog(catalogs, selection);
        Catalog filtered; filtered.records = matches.at("records");
        auto report = catalog_provider_summary({filtered}, bounds);
        report["format"] = "cx-catalog-provider-summary/1";
        report["sources"] = matches.at("sources"); report["matchingRecords"] = matches.at("total");
        report["ok"] = !report.contains("error"); report["consumptionAllowed"] = false;
        return report;
    }
    if (operation == "local-export") {
        LocalExportOptions selected;
        const auto format = request.value("format", string("jsonl"));
        if (format == "csv") selected.format = LocalExportFormat::csv;
        else if (format != "jsonl") fail("catalog_request", "local export format must be csv or jsonl");
        selected.max_records = bounded_size(request, "maxRecords", selected.max_records, 1, 1000000);
        selected.max_output_bytes = bounded_size(request, "maxOutputBytes", selected.max_output_bytes, 1, 128u*1024u*1024u);
        auto selection = query(request);
        if (selection.operation != "search" && selection.operation != "show") fail("catalog_request", "local export requires a record search or show query");
        auto result = export_catalog_local(inputs(request), selection, selected);
        result["schema"] = "cx-catalog-local-export/1"; result["consumptionAllowed"] = false;
        return result;
    }
    if (operation == "shards") return shard_export(single_input(request), request);
    if (operation == "facets") return catalog_facets(inputs(request), query(request));
    if (operation == "page") return query_catalog_page(inputs(request), query(request), page_cursor(request));
    if (operation == "suggestions") {
        std::vector<CatalogSuggestionRecord> records;
        for (const auto& catalog : inputs(request)) for (const auto& record : catalog.records) {
            const auto identity = record.value("identity", Json::object());
            const auto id = record.value("id", string{});
            const auto provider = identity.value("provider", string{});
            const auto registry = identity.value("registry", string{});
            const auto name = identity.value("name", string{});
            if (id.empty() || provider.empty() || registry.empty() || name.empty()) continue;
            if (request.contains("provider") && request.at("provider") != provider) continue;
            if (request.contains("registry") && request.at("registry") != registry) continue;
            records.push_back({provider, registry, id, name});
        }
        const CatalogSuggestions index(records);
        const auto limit = bounded_size(request, "limit", 25, 0, catalog_suggestions_max_limit);
        const auto query = request.value("text", string{});
        const auto matches = request.value("prefix", true) ? index.complete(query, limit) : index.search(query, limit);
        Json rows = Json::array();
        for (const auto& match : matches) {
            const auto& r = match.record;
            rows.push_back({{"name", r.name}, {"id", r.native_id}, {"provider", r.provider},
                            {"registry", r.registry}, {"label", match.label}});
        }
        return {{"format", "cx-native-catalog-suggestions/1"}, {"records", std::move(rows)}, {"indexSize", index.size()}};
    }
    if (operation == "reverse-dependencies") {
        ReverseDependencyQuery selection;
        selection.transitive = request.value("transitive", true);
        selection.offset = bounded_size(request, "offset", 0, 0, 1000000);
        selection.limit = bounded_size(request, "limit", 25, 0, 1000);
        selection.package = request.value("name", string{});
        selection.version = request.value("version", string{});
        selection.provider = request.value("dependentProvider", string{});
        selection.registry = request.value("dependentRegistry", string{});
        if (request.contains("source")) {
            selection.upstream = required(request, "id");
            auto result = query_catalog_reverse_dependencies(document(path(required(request, "source"))), selection);
            result["format"] = "cx-native-catalog-reverse/1";
            return result;
        }
        TransitiveQuery exploration;
        exploration.id = required(request, "id");
        exploration.provider = required(request, "provider");
        exploration.registry = request.value("registry", string{});
        exploration.direction = "dependents";
        exploration.max_depth = selection.transitive ? bounded_size(request, "maxDepth", exploration.max_depth, 1, 64) : 1;
        exploration.max_nodes = bounded_size(request, "maxNodes", exploration.max_nodes, 1, Bounds{}.max_records);
        const auto explored = explore_catalog_transitive(inputs(request), exploration);
        auto identifier = [](std::size_t catalog, const string& id) { return std::to_string(catalog) + ":" + id; };
        const auto root = explored.at("root");
        selection.upstream = identifier(root.at("catalogIndex").get<std::size_t>(), root.at("id").get<string>());
        std::map<string, Json> nodes;
        for (const auto& path : explored.at("paths")) for (const auto& node : path) {
            const auto id = identifier(node.at("catalogIndex").get<std::size_t>(), node.at("id").get<string>());
            nodes.try_emplace(id, Json{{"id", id}, {"identity", node.at("identity")},
                                      {"catalogIndex",node.at("catalogIndex")},{"nativeId",node.at("id")}});
        }
        Json graph{{"records", Json::array()}, {"edges", Json::array()}};
        for (const auto& [id, node] : nodes) graph["records"].push_back(node);
        for (const auto& edge : explored.at("edges")) {
            if (edge.value("status", string{}) != "resolved") continue;
            const auto dependency = identifier(edge.at("fromCatalogIndex").get<std::size_t>(), edge.at("fromId").get<string>());
            const auto dependent = identifier(edge.at("toCatalogIndex").get<std::size_t>(), edge.at("toId").get<string>());
            if (nodes.contains(dependent) && nodes.contains(dependency))
                graph["edges"].push_back({{"from",dependent},{"to",dependency}});
        }
        auto result = query_catalog_reverse_dependencies(graph, selection);
        for (auto& record : result["records"]) {
            const auto node = nodes.at(record.at("id").get<string>());
            record["nativeId"] = node.at("nativeId");
            record["catalogIndex"] = node.at("catalogIndex");
        }
        result["format"] = "cx-native-catalog-reverse/1";
        result["root"] = root;
        result["ambiguities"] = explored.at("ambiguous");
        result["unresolved"] = explored.at("unresolved");
        result["nodeBudget"] = explored.at("nodeBudget");
        return result;
    }
    if (operation == "transitive") {
        TransitiveQuery selection;
        selection.id = required(request, "id");
        selection.provider = required(request, "provider");
        selection.registry = request.value("registry", string{});
        selection.direction = request.value("direction", string("dependencies"));
        selection.max_depth = bounded_size(request, "maxDepth", selection.max_depth, 0, 64);
        selection.max_nodes = bounded_size(request, "maxNodes", selection.max_nodes, 1, Bounds{}.max_records);
        return explore_catalog_transitive(inputs(request), selection);
    }
    if (operation == "timeline") {
        CatalogTimelineQuery selection;
        selection.provider = required(request, "provider");
        selection.registry = required(request, "registry");
        selection.package = request.contains("package") ? required(request, "package") : required(request, "name");
        selection.limit = bounded_size(request, "limit", selection.limit, 0, 1000000);
        const auto history = request.contains("history") ? request.at("history") : document(path(required(request, "source")));
        try { return catalog_timeline(history, selection); }
        catch (const std::invalid_argument& error) { fail("catalog_timeline", error.what()); }
    }
    if (operation == "sync") {
        SyncOptions options;
        options.replace = request.value("replace", false);
        options.offline = request.value("offline", false);
        return sync_catalog(required(request, "source"), path(required(request, "store")), options);
    }
    if (operation == "import") {
        StoreOptions options;
        options.replace = request.value("replace", false);
        return import_catalog(path(required(request, "source")), path(required(request, "store")), options);
    }
    if (operation == "index") return index_catalog(single_input(request), path(required(request, "database")));
    if (operation == "index-update") return index_catalog_incremental(single_input(request),path(required(request,"database")));
    if (operation == "aliases" || operation == "alias-query") {
        auto declared_aliases = document(path(required(request,"source")));
        if (declared_aliases.is_object() && declared_aliases.value("format", string{}) == "cx-catalog-view/1" &&
            declared_aliases.contains("manifest") && declared_aliases.at("manifest").is_object() && declared_aliases.at("manifest").contains("aliases"))
            declared_aliases = declared_aliases.at("manifest").at("aliases");
        else if (declared_aliases.is_object() && (declared_aliases.value("format", string{}) == "cx-catalog-observation-shards/1" ||
            declared_aliases.value("format", string{}) == "cx-upstream-catalog/1") && declared_aliases.contains("aliases"))
            declared_aliases = declared_aliases.at("aliases");
        const auto aliases=parse_catalog_aliases(declared_aliases.dump());
        if(operation=="aliases") return describe_catalog_aliases(aliases);
        Json originals=Json::array();
        for(const auto& catalog:inputs(request)) for(const auto& record:catalog.records) {
            if(originals.size()>=Bounds{}.max_records) fail("catalog_bounds_exceeded","alias candidate records exceed budget");
            originals.push_back(record);
        }
        const auto result=query_catalog_alias(aliases,required(request,"name"),required(request,"scope"),originals);
        return {{"format","cx-catalog-alias-query/1"},{"ok",result.error==AliasError::none},{"status",alias_error_name(result.error)},
                {"originalRecords",result.originals}};
    }
    if (operation == "query-index") return query_catalog_index(path(required(request, "database")), query(request));
    if (operation == "publish") {
        auto catalog = single_input(request);
        if (catalog.manifest.value("viewOnly", false))
            fail("catalog_material_required", "a metadata view has no publication shards; publish its original catalog directory");
        StoreOptions options;
        options.replace = request.value("replace", false);
        return publish_catalog(catalog, path(required(request, "destination")), options);
    }
    if (operation == "collect") return collect_catalog_snapshot(request);
    if (operation == "collection-delta") {
        auto snapshots = inputs(request);
        if (snapshots.size() != 2) fail("catalog_input_required", "collection-delta requires two catalog views in old/new order");
        CollectionResult before{snapshots[0].records, snapshots[0].coverage, Json::array()};
        CollectionResult after{snapshots[1].records, snapshots[1].coverage, Json::array()};
        return collection_delta(before, after);
    }
    if (operation == "native-index") return view(native_index_catalog(path(required(request, "source"))));
    if (operation == "update") {
        const auto delta = request.contains("delta") ? request.at("delta") : document(path(required(request, "deltaFile")));
        return view(update_catalog(single_input(request), delta, required(request, "snapshot")));
    }
    if (operation == "candidates") return catalog_candidates(inputs(request), request.value("candidate", request));
    if (operation == "pipeline") {
        const auto spec = request.contains("steps") ? request.at("steps")
            : document(path(required(request, "source")), 8u * 1024 * 1024);
        const auto &steps = spec.is_object() ? spec.at("steps") : spec;
        return catalog_pipeline(path(required(request, "state")), steps, [](const Json &step) {
            const string operation = step.at("operation").get<string>();
            if (operation == "pipeline") fail("catalog_request", "nested pipelines are unsupported");
            return dispatch_catalog_flow(operation, step.value("request", Json::object()));
        });
    }
    fail("catalog_operation", "unknown catalog flow: " + operation);
}
Json catalog_flow_request(const Options &options) {
    Json request = Json::object();
    if (!options.catalog_request.empty()) {
        request = document(path(options.catalog_request), 8u * 1024 * 1024);
        if (!request.is_object()) fail("catalog_request", "--request must contain a JSON object");
    }
    if (!options.catalog_inputs.empty()) request["catalogs"] = options.catalog_inputs;
    if (!options.catalog_store.empty()) request["store"] = options.catalog_store;
    if (!options.source.empty()) request["source"] = options.source;
    if (!options.catalog_database.empty()) request["database"] = options.catalog_database;
    if (!options.catalog_state.empty()) request["state"] = options.catalog_state;
    if (!options.catalog_snapshot.empty()) request["snapshot"] = options.catalog_snapshot;
    if (!options.out.empty() && options.catalog_operation == "publish") request["destination"] = options.out;
    if (!options.out.empty() && options.catalog_operation == "publish-local") request["destination"] = options.out;
    if (!options.out.empty() && options.catalog_operation == "sync-local") request["destination"] = options.out;
    if (!options.out.empty() && options.catalog_operation == "shards") request["destination"] = options.out;
    if (!options.out.empty() && options.catalog_operation == "resume-page") request["destination"] = options.out;
    if (!options.out.empty() && options.catalog_operation == "snapshot-delta") request["destination"] = options.out;
    if (!options.out.empty() && (options.catalog_operation == "index" || options.catalog_operation == "index-update")) request["database"] = options.out;
    if (!options.query.empty()) request["text"] = options.query;
    if (options.catalog_operation == "complete" && options.query.empty() && !options.arg.empty()) request["text"] = options.arg;
    const string name = options.catalog_name.empty() && options.catalog_operation != "complete" ? options.arg : options.catalog_name;
    if (!name.empty()) request["name"] = name;
    if (!options.catalog_provider.empty()) request["provider"] = options.catalog_provider;
    if (!options.catalog_registry.empty()) request["registry"] = options.catalog_registry;
    if (!options.catalog_version.empty()) request["version"] = options.catalog_version;
    if (!options.catalog_id.empty()) request["id"] = options.catalog_id;
    if (!options.catalog_role.empty()) request["role"] = options.catalog_role;
    if (!options.catalog_scope.empty()) request["scope"] = options.catalog_scope;
    if (!options.catalog_export_format.empty()) request["format"] = options.catalog_export_format;
    if (options.catalog_operation == "local-export" && !request.contains("format") && !options.out.empty()) {
        auto extension = path(options.out).extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (extension == ".csv") request["format"] = "csv";
    }
    if (options.force) request["replace"] = true;
    if (options.offline) request["offline"] = true;
    if (options.catalog_include_package) request["includePackage"] = true;
    if (!request.contains("limit")) request["limit"] = options.catalog_limit;
    return request;
}
}
