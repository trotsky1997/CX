// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_offline_inputs.hpp"
#include "../src/catalog_shard_reader.hpp"
#include "../src/catalog_shard_plan.hpp"
#include "../src/catalog_flow_dispatch.hpp"
#include <cassert>
using namespace cx;
using namespace cx::upstream_native;
namespace {
Json record(const char* id) {
    return {{"format", "cx-upstream-record/1"}, {"id", id}, {"recordSha256", "opaque-fixture-value"},
        {"identity", {{"provider", "p"}, {"registry", "r"}, {"name", "same"}, {"version", "1"}}},
        {"package", {{"format", "cx-package/1"}, {"name", "same"}, {"version", "1"}}}, {"capability", "metadata-only"}};
}
}
int main() {
    Temp temporary; const auto root = temporary.dir / "catalog";
    Catalog catalog; catalog.manifest = {{"snapshotId", "snapshot-one"}};
    catalog.records = Json::array({record("one"), record("two")});
    ShardPlanOptions options; options.max_records_per_shard = 1; options.index_record_ids = true;
    const auto delivery = plan_catalog_shards(catalog, options);
    for (const auto& [relative, content] : delivery.files) {
        const auto file = root / path(relative); fs::create_directories(file.parent_path()); write(file, content);
    }
    const auto manifest = Json::parse(read(root / "catalog.json"));
    Path missing;
    for (const auto& shard : manifest.at("shards")) if (shard.at("recordIds")[0] == "two") missing = root / path(shard.at("path").get<string>());
    assert(!missing.empty()); fs::remove(missing);
    OfflineCatalogSelection chosen; chosen.provider = "p"; chosen.coordinate = "one";
    const auto planned = offline_catalog_query_plan(root, chosen);
    assert(planned.at("complete") == true && planned.at("readableShards").size() == 1 && planned.at("missingShards").empty());
    assert(planned.at("inventoryOnly") == true && planned.at("recordsRead") == false && planned.at("snapshotId") == "snapshot-one");
    Query query; query.provider = "p"; query.id = "one";
    const auto actual = query_catalog_paths({root}, query);
    assert(actual.at("ok") == true && actual.at("returned") == 1 && actual.at("records")[0].at("id") == "one");
    assert(actual.at("shards").at("skippedRecordId") == 1 && actual.at("shards").at("read") == 1);
    query.id = "two";
    const auto unavailable = query_catalog_paths({root}, query);
    assert(unavailable.at("ok") == false && unavailable.at("errors")[0].at("status") == "missing");
    assert(unavailable.at("offlinePlans")[0].at("missingShards").size() == 1);
    const auto flow = dispatch_catalog_flow("offline-plan", {{"catalogs", Json::array({u8(root)})}, {"provider", "p"}, {"id", "one"}});
    assert(flow.at("ok") == true && flow.at("plans")[0].at("selection").at("recordId") == "one");

    auto legacy = manifest;
    for (auto& shard : legacy["shards"]) { shard.erase("recordIds"); shard.erase("recordIdsComplete"); }
    write(root / "catalog.json", legacy.dump());
    query.id = "one";
    assert(query_catalog_paths({root}, query).at("ok") == false); // unknown inventory cannot exclude the missing shard
    assert(offline_catalog_query_plan(root, chosen).at("missingShards").size() == 1);
    auto changed = legacy; changed["snapshotId"] = "snapshot-two";
    const auto old_scope = catalog_offline_index(root, legacy).catalog_identity;
    assert(old_scope != catalog_offline_index(root, changed).catalog_identity);
    options.max_indexed_record_ids = 1; options.max_records_per_shard = 2;
    const auto bounded = plan_catalog_shards(catalog, options);
    const auto partial = Json::parse(bounded.files.at("catalog.json"));
    assert(partial.at("shards")[0].at("recordIdsComplete") == false && partial.at("shards")[0].at("recordIds").empty());
}
