// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_shard_plan.hpp"

#include <cassert>
#include <cstddef>
#include <string>

using cx::upstream_native::Catalog;
using cx::upstream_native::ShardPlanOptions;
using cx::upstream_native::plan_catalog_shards;

namespace {

cx::Json record(const std::string& id, const std::string& provider,
                const std::string& name) {
    return cx::Json{
        {"format", "cx-upstream-record/1"},
        {"id", id},
        {"recordSha256", std::string(64, 'a')},
        {"sourceIds", cx::Json::array({"snapshot-main"})},
        {"identity", {{"provider", provider}, {"registry", "stable"},
                      {"name", name}, {"version", "1.0"}}},
        {"capability", "metadata-only"},
        {"package", {{"format", "cx-package/1"}, {"id", id},
                      {"provider", provider}, {"registry", "stable"},
                      {"name", name}, {"version", "1.0"}}}
    };
}

} // namespace

int main() {
    Catalog catalog;
    catalog.manifest = cx::Json{
        {"snapshotId", "snapshot-main"},
        {"sources", cx::Json::array({cx::Json{
            {"id", "snapshot-main"}, {"provider", "alpha"},
            {"registry", "stable"},
            {"snapshot", {{"transport", "snapshot"}, {"revision", "r1"}}},
            {"coverage", {{"status", "complete"}, {"scope", "current"},
                           {"currentCatalog", true}, {"historicalVersions", false},
                           {"targets", cx::Json::array({"x64"})}, {"truncated", false}}},
            {"files", cx::Json::array({"input/records.jsonl"})}
        }})}
    };
    catalog.coverage = {{"status", "complete"}, {"scope", "current"},
                        {"currentCatalog", true}, {"historicalVersions", false},
                        {"targets", cx::Json::array({"x64"})}, {"truncated", false}};
    catalog.records = cx::Json::array({
        record("native-1", "alpha", "café"),
        record("native-2", "alpha", "東京"),
        record("native-3", "alpha", "third"),
        record("native-4", "beta", "fourth")
    });

    ShardPlanOptions options;
    options.max_records_per_shard = 2;
    options.max_uncompressed_shard_bytes = 4096;
    const auto plan = plan_catalog_shards(catalog, options);
    assert(plan.files.count("catalog.json") == 1);

    const auto manifest = cx::Json::parse(plan.files.at("catalog.json"));
    assert(manifest.at("format") == "cx-upstream-catalog/1");
    assert(manifest.at("sources") == catalog.manifest.at("sources"));
    assert(manifest.at("coverage") == catalog.coverage);
    assert(manifest.at("shards").size() == 3);

    std::size_t total_records = 0;
    for (const auto& entry : manifest.at("shards")) {
        const std::string path = entry.at("path").get<std::string>();
        assert(path.find("..") == std::string::npos);
        const auto& payload = plan.files.at(path);
        assert(payload.size() == entry.at("uncompressedBytes").get<std::size_t>());
        assert(entry.at("recordCount").get<std::size_t>() <= options.max_records_per_shard);
        assert(payload.size() <= options.max_uncompressed_shard_bytes);
        std::size_t shard_count = 0;
        std::size_t pos = 0;
        while (pos < payload.size()) {
            const auto end = payload.find('\n', pos);
            assert(end != std::string::npos);
            const auto item = cx::Json::parse(payload.substr(pos, end - pos));
            assert(item.at("format") == "cx-upstream-record/1");
            assert(item.at("id").is_string());
            assert(item.at("recordSha256").is_string());
            assert(item.at("identity").is_object());
            assert(item.at("package").is_object());
            ++shard_count;
            ++total_records;
            pos = end + 1;
        }
        assert(shard_count == entry.at("recordCount").get<std::size_t>());
    }
    assert(total_records == catalog.records.size());

    const auto repeated = plan_catalog_shards(catalog, options);
    assert(repeated.files == plan.files);
    return 0;
}
