// SPDX-License-Identifier: Apache-2.0
#include "catalog_shard_plan.hpp"

#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace cx::upstream_native {
namespace {

std::string compact_json(const Json& value) {
    return value.dump(-1, ' ', false, Json::error_handler_t::strict);
}

std::string provider_of(const Json& record) {
    if (record.is_object()) {
        const auto identity = record.find("identity");
        if (identity != record.end() && identity->is_object()) {
            const auto provider = identity->find("provider");
            if (provider != identity->end() && provider->is_string())
                return provider->get<std::string>();
        }
        const auto package = record.find("package");
        if (package != record.end() && package->is_object()) {
            const auto provider = package->find("provider");
            if (provider != package->end() && provider->is_string())
                return provider->get<std::string>();
        }
    }
    throw std::invalid_argument("catalog record has no string provider");
}

std::string provider_segment(std::string_view provider) {
    static constexpr char hex[] = "0123456789abcdef";
    // Lowercase hex keeps distinct native providers distinct on both case-
    // sensitive and case-insensitive filesystems, including escape-like names.
    std::string out = "provider-";
    out.reserve(9 + provider.size() * 2);
    for (unsigned char ch : provider) {
        out.push_back(hex[ch >> 4]);
        out.push_back(hex[ch & 15]);
    }
    return out;
}

std::string shard_path(const std::string& provider, std::size_t ordinal) {
    std::ostringstream out;
    out << "shards/" << provider_segment(provider) << '/'
        << std::setw(6) << std::setfill('0') << ordinal << ".jsonl";
    return out.str();
}

struct PendingShard {
    std::string path;
    std::string bytes;
    std::size_t records = 0;
    Json record_ids = Json::array();
    bool record_ids_complete = true;
};

} // namespace

CatalogShardPlan plan_catalog_shards(const Catalog& catalog,
                                     const ShardPlanOptions& options) {
    if (options.max_records_per_shard == 0 || options.max_uncompressed_shard_bytes == 0)
        throw std::invalid_argument("shard limits must be greater than zero");
    if (!catalog.records.is_array())
        throw std::invalid_argument("catalog records must be an array");
    if (!catalog.coverage.is_object())
        throw std::invalid_argument("catalog coverage must be an object");

    // std::map fixes provider order while preserving source order within each
    // provider, so the plan is repeatable for a given owning Catalog value.
    std::map<std::string, std::vector<const Json*>> grouped;
    for (const auto& record : catalog.records) {
        if (options.observation_records && record.value("capability", std::string{}) != "metadata-only")
            throw std::invalid_argument("observation shards accept metadata-only records");
        grouped[provider_of(record)].push_back(&record);
    }

    CatalogShardPlan result;
    Json manifest = Json::object();
    if (catalog.manifest.is_object()) manifest = catalog.manifest;
    manifest["format"] = options.observation_records ? "cx-catalog-observation-shards/1" : "cx-upstream-catalog/1";
    if (options.observation_records) { manifest["metadataOnly"] = true; manifest["consumptionAllowed"] = false; }
    manifest["compression"] = "none";
    manifest["coverage"] = catalog.coverage;
    manifest["shards"] = Json::array();
    manifest["sharding"] = Json{
        {"maxRecordsPerShard", options.max_records_per_shard},
        {"maxUncompressedShardBytes", options.max_uncompressed_shard_bytes}
    };

    std::size_t global_shard = 0;
    for (const auto& provider_group : grouped) {
        const auto& provider = provider_group.first;
        PendingShard shard;
        std::size_t provider_shard = 0;
        auto flush = [&]() {
            if (shard.records == 0) return;
            result.files.emplace(shard.path, shard.bytes);
            manifest["shards"].push_back(Json{
                {"path", shard.path},
                {"compression", "none"},
                {"recordCount", shard.records},
                {"uncompressedBytes", shard.bytes.size()},
                {"provider", provider}
            });
            if (options.index_record_ids) {
                manifest["shards"].back()["recordIds"] = shard.record_ids;
                manifest["shards"].back()["recordIdsComplete"] = shard.record_ids_complete;
            }
            ++global_shard;
            shard = PendingShard{};
        };

        for (const Json* record : provider_group.second) {
            const std::string line = compact_json(*record) + "\n";
            if (line.size() > options.max_uncompressed_shard_bytes)
                throw std::length_error("a catalog record exceeds the shard byte limit");
            if (shard.records != 0 &&
                (shard.records >= options.max_records_per_shard ||
                 line.size() > options.max_uncompressed_shard_bytes - shard.bytes.size())) {
                flush();
            }
            if (shard.records == 0) shard.path = shard_path(provider, provider_shard++);
            shard.bytes += line;
            if (options.index_record_ids && shard.record_ids_complete) {
                if (shard.record_ids.size() >= options.max_indexed_record_ids || !record->contains("id") ||
                    !record->at("id").is_string() || record->at("id").get_ref<const string&>().empty()) {
                    shard.record_ids_complete = false; shard.record_ids = Json::array();
                } else shard.record_ids.push_back(record->at("id"));
            }
            ++shard.records;
        }
        flush();
    }

    result.files.emplace("catalog.json", compact_json(manifest) + "\n");
    return result;
}

} // namespace cx::upstream_native
