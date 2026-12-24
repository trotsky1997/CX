// SPDX-License-Identifier: Apache-2.0
#include "catalog_offline_inputs.hpp"
#include "catalog_read_detail.hpp"
#include "catalog_local_publication.hpp"
namespace cx::upstream_native {
OfflineCatalogIndex catalog_offline_index(const Path& directory, const Json& manifest) {
    using namespace catalog_read_detail;
    if (!manifest.is_object() ||
        !manifest.contains("shards") || !manifest.at("shards").is_array()) fail("catalog_offline", "offline query planning requires a local shard manifest");
    static_cast<void>(observation_catalog(manifest));
    const auto root = fs::absolute(directory).lexically_normal();
    OfflineCatalogIndex result;
    result.catalog_identity = Json{{"root", u8(root)}, {"snapshotId", manifest.value("snapshotId", Json{})},
        {"catalogId", manifest.value("id", Json{})}}.dump();
    for (const auto& declaration : manifest.at("shards")) {
        if (!declaration.is_object()) fail("catalog_offline", "shard declaration must be an object");
        require_string(declaration, "path");
        const auto relative = relative_path(declaration.at("path"), "shard");
        OfflineCatalogShard shard;
        shard.path = u8(relative);
        if (declaration.contains("provider")) { require_string(declaration, "provider"); shard.provider = declaration.at("provider").get<string>(); }
        if (declaration.contains("recordIds")) {
            if (!declaration.at("recordIds").is_array()) fail("catalog_offline", "shard.recordIds must be an array");
            for (const auto& id : declaration.at("recordIds")) {
                if (!id.is_string() || id.get_ref<const string&>().empty()) fail("catalog_offline", "shard.recordIds must contain nonempty native record IDs");
                shard.coordinates.push_back(id.get<string>());
            }
        }
        if (declaration.contains("recordIdsComplete") && !declaration.at("recordIdsComplete").is_boolean()) fail("catalog_offline", "recordIdsComplete must be boolean");
        shard.coordinates_complete = declaration.contains("recordIds") && declaration.value("recordIdsComplete", false);
        std::error_code error;
        const auto status = fs::symlink_status(root / relative, error);
        // Presence is only an inventory fact; the actual reader still applies
        // its established ordinary-file/path/compression/input boundaries.
        shard.available = !error && fs::exists(status);
        result.shards.push_back(std::move(shard));
    }
    return result;
}
Json offline_catalog_plan_json(const OfflineCatalogQueryPlan& plan) {
    return {{"format", "cx-catalog-offline-query-plan/1"}, {"catalogIdentity", plan.scope.catalog_identity},
        {"selection", {{"provider", plan.scope.selection.provider ? Json(*plan.scope.selection.provider) : Json{}},
                       {"recordId", plan.scope.selection.coordinate ? Json(*plan.scope.selection.coordinate) : Json{}}}},
        {"readableShards", plan.readable_shards}, {"missingShards", plan.missing_shards}, {"complete", plan.complete()},
        {"inventoryOnly", true}, {"recordsRead", false}, {"consumptionAllowed", false}};
}
Json offline_catalog_query_plan(const Path& input, const OfflineCatalogSelection& selected, const Bounds& bounds, const string& snapshot) {
    using namespace catalog_read_detail;
    const auto source = select_catalog_publication(input, snapshot, bounds);
    const auto root = fs::absolute(source.path).lexically_normal();
    const auto file = checked_file(root, Json("catalog.json"), "manifest");
    const auto manifest = parse_json(read_bounded(file, bounds.max_manifest_bytes, "catalog manifest"), "catalog manifest", bounds.max_depth);
    if (!snapshot.empty() && manifest.value("snapshotId", string{}) != snapshot)
        fail("catalog_snapshot_selection", "selected manifest does not declare the requested snapshot ID");
    auto result = offline_catalog_plan_json(plan_offline_catalog_query(catalog_offline_index(root, manifest), selected));
    result["root"] = u8(root); result["snapshotId"] = manifest.value("snapshotId", Json{});
    result["coverage"] = manifest.value("coverage", Json::object());
    if (!source.publication.is_null()) result["publication"] = source.publication;
    return result;
}
}
