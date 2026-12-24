// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_compressed_plan.hpp"
#include "../src/native_catalog_extensions.hpp"
#include <cassert>
using namespace cx;
using namespace cx::upstream_native;
template<class Work> void rejects(Work work) { bool caught = false; try { work(); } catch (const std::invalid_argument&) { caught = true; } assert(caught); }
int main() {
    Catalog catalog; catalog.manifest = {{"snapshotId", "caller-version"}}; catalog.coverage = {{"complete", false}};
    catalog.records.push_back({{"format", "cx-upstream-record/1"}, {"id", "p/r/alpha"}, {"capability", "metadata-only"},
        {"identity", {{"provider", "p"}, {"registry", "r"}, {"name", "alpha"}, {"version", "1"}}},
        {"package", {{"name", "alpha"}, {"metadata", string(4096, 'a')}}}});
    ShardPlanOptions shard; shard.observation_records = true; shard.index_record_ids = true;
    const auto plain = plan_catalog_shards(catalog, shard);
    CompressedShardPlanOptions options; options.shard_version = "explicit-v1"; options.require_smaller_output = false; options.fallback_to_uncompressed = false;
    assert(options.include_content_hash == false);
    const auto compressed = compress_catalog_shard_plan(plain, options);
    const auto manifest = Json::parse(compressed.files.at("catalog.json"));
    assert(manifest.at("format") == "cx-catalog-observation-shards/1" && manifest.at("compression") == "gzip");
    const auto& entry = manifest.at("shards")[0];
    const auto name = entry.at("path").get<string>();
    assert(name.ends_with(".explicit-v1.gz") && entry.at("recordIds") == Json::array({"p/r/alpha"}));
    const auto original = Json::parse(plain.files.at("catalog.json")).at("shards")[0].at("path").get<string>();
    assert(decode_catalog_gzip(compressed.files.at(name), Bounds{}.max_expanded_bytes) == plain.files.at(original));
    assert(manifest.at("coverage").at("complete") == false && manifest.at("consumptionAllowed") == false);
    auto fallback = options; fallback.fallback_to_uncompressed = true; fallback.compressor = [](std::string_view) { return string{}; };
    assert(Json::parse(compress_catalog_shard_plan(plain, fallback).files.at("catalog.json")).at("compression") == "none");
    auto unsupported = options; unsupported.include_content_hash = true;
    rejects([&] { compress_catalog_shard_plan(plain, unsupported); });
    unsupported = options; unsupported.shard_version = "../outside";
    rejects([&] { compress_catalog_shard_plan(plain, unsupported); });
    shard.observation_records = false;
    rejects([&] { compress_catalog_shard_plan(plan_catalog_shards(catalog, shard), options); });
    Catalog empty; empty.manifest = Json::object(); shard.observation_records = true;
    assert(Json::parse(compress_catalog_shard_plan(empty, shard, options).files.at("catalog.json")).at("shards").empty());
}
