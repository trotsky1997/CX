// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_shard_reader.hpp"
#include "../src/catalog_shard_plan.hpp"
#include "../src/catalog_flow_dispatch.hpp"
#include <cassert>
#include <limits>

namespace {
using namespace cx;
using namespace cx::upstream_native;
Json record(string id, string provider, string name, string version = "1", Json dependencies = Json::array()) {
    Json identity{{"provider",provider},{"registry","r"},{"name",name},{"version",version},
        {"revision","observed-r1"},{"variant",{{"triplet","local"}}}};
    return {{"format","cx-upstream-record/1"},{"id",id},{"identity",identity},
        {"recordSha256","caller-supplied-opaque-fixture-value"},{"sourceIds",{"source-1"}},
        {"capability","metadata-only"},{"package",{{"format","cx-package/1"},{"id",id},
            {"provider",provider},{"registry","r"},{"name",name},{"version",version},{"dependencies",dependencies}}}};
}
Catalog catalog(Json records) {
    Catalog result;
    result.records = std::move(records);
    result.coverage = {{"status","observed"}};
    result.manifest = {{"snapshotId","snapshot-1"},{"sources",Json::array({
        Json{{"id","source-1"},{"provider","p"},{"registry","r"},
            {"snapshot",{{"revision","r1"}}},{"coverage",{{"status","observed"}}}}})}};
    return result;
}
void write_plan(const Path& root, const Catalog& value, std::size_t per_shard = 1) {
    ShardPlanOptions options;
    options.max_records_per_shard = per_shard;
    const auto plan = plan_catalog_shards(value, options);
    for (const auto& [name, bytes] : plan.files) {
        const auto file = root / path(name);
        fs::create_directories(file.parent_path());
        write(file, bytes);
    }
}
Json manifest(const Path& root) { return Json::parse(read(root / "catalog.json")); }

void provider_selection_preserves_source_and_query_contract() {
    Temp temporary;
    const auto root = temporary.dir / "catalog";
    write_plan(root, catalog(Json::array({record("p1","p","alpha","1",{"beta"}),
        record("p2","p","alpha","2"),record("q1","q","alpha","9")})));
    const auto meta = manifest(root);
    for (const auto& shard : meta.at("shards")) if (shard.at("provider") == "q")
        fs::remove(root / path(shard.at("path").get<string>()));
    Query query;
    query.provider = "p";
    query.name = "alpha";
    query.limit = 1;
    auto result = query_catalog_paths({root}, query);
    assert(result.at("ok") == true && result.at("readMode") == "shard-stream");
    assert(result.at("total") == 2 && result.at("returned") == 1 && result.at("truncated") == true);
    assert(result.at("shards").at("read") == 2 && result.at("shards").at("skippedProvider") == 1);
    assert(result.at("sources")[0].at("snapshotId") == "snapshot-1");
    assert(result.at("records")[0].at("identity").at("provider") == "p");
    query.limit = 10;
    query.operation = "versions";
    result = query_catalog_paths({root}, query);
    assert(result.at("returned") == 2);
    assert(result.at("records")[0].at("identity").at("revision") == "observed-r1");
    assert(result.at("records")[0].at("identity").at("variant").at("triplet") == "local");
    query.operation = "dependencies";
    result = query_catalog_paths({root}, query);
    assert(result.at("records")[0].at("recordId") == "p1");
    assert(result.at("records")[0].at("identity").at("provider") == "p");
    assert(result.at("records")[0].at("dependencies") == Json::array({"beta"}));
    query.provider.clear();
    result = query_catalog_paths({root}, query);
    assert(result.at("ok") == false && result.at("incomplete") == true);
    assert(result.at("total") == 2 && result.at("shards").at("missing") == 1);
    assert(result.at("errors")[0].at("code") == "catalog_shard_missing");
}

void failed_late_shard_rolls_back_its_records() {
    Temp temporary;
    const auto good = temporary.dir / "good", bad = temporary.dir / "bad";
    write_plan(good, catalog(Json::array({record("good","p","good")})));
    Json many = Json::array();
    for (unsigned i = 0; i != 150; ++i) many.push_back(record("bad-" + std::to_string(i),"p","alpha",std::to_string(i)));
    write_plan(bad, catalog(std::move(many)), 200);
    auto meta = manifest(bad);
    meta["shards"][0]["recordCount"] = 151;
    write(bad / "catalog.json", meta.dump());
    Query query;
    query.limit = 3;
    const auto result = query_catalog_paths({good,bad}, query);
    assert(result.at("ok") == false && result.at("total") == 1 && result.at("returned") == 1);
    assert(result.at("records")[0].at("id") == "good");
    assert(result.at("errors")[0].at("code") == "catalog_count");
    assert(result.at("shards").at("failed") == 1);
}

void old_views_remain_queryable_and_writer_uses_existing_record_shape() {
    Temp temporary;
    auto value = catalog(Json::array({record("view","p","view")}));
    const auto file = temporary.dir / "view.json";
    write(file, Json{{"format","cx-catalog-view/1"},{"manifest",value.manifest},
        {"coverage",value.coverage},{"records",value.records}}.dump());
    Query query;
    query.include_package = true;
    const auto result = query_catalog_paths({file}, query);
    assert(result.at("ok") == true && result.at("readMode") == "owning-input");
    assert(result.at("records")[0].at("id") == "view");
    value.records[0].erase("recordSha256");
    write(file, Json{{"format","cx-catalog-view/1"},{"manifest",value.manifest},
        {"coverage",value.coverage},{"records",value.records}}.dump());
    bool rejected = false;
    const auto destination = temporary.dir / "not-written";
    try {
        static_cast<void>(dispatch_catalog_flow("shards", {{"catalogs",{u8(file)}},{"destination",u8(destination)}}));
    } catch (const internal::Failure& error) { rejected = error.code == "catalog_schema"; }
    assert(rejected && !fs::exists(destination));
}
} // namespace

int main() {
    provider_selection_preserves_source_and_query_contract();
    failed_late_shard_rolls_back_its_records();
    old_views_remain_queryable_and_writer_uses_existing_record_shape();
}
