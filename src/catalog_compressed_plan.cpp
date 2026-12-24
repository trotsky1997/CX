// SPDX-License-Identifier: Apache-2.0
#include "catalog_compressed_plan.hpp"
#include "catalog_gzip_writer.hpp"
#include "catalog_read_detail.hpp"
#include <limits>
#include <set>
#include <stdexcept>
namespace cx::upstream_native {
namespace {
bool version_token(const string& value) {
    if (value.empty() || value.size() > 64 || value == "." || value == "..") return false;
    for (const unsigned char c : value) if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.')) return false;
    return true;
}
void add(std::size_t& total, std::size_t amount) {
    if (amount > (std::numeric_limits<std::size_t>::max)() - total) throw std::length_error("catalog compressed plan exceeds its byte range");
    total += amount;
}
}
string encode_catalog_gzip(std::string_view input) { const Bounds bounds; return encode_catalog_gzip(input, bounds.max_expanded_bytes, bounds.max_shard_bytes); }
CatalogShardPlan compress_catalog_shard_plan(const CatalogShardPlan& plan, const CompressedShardPlanOptions& options) {
    if (options.include_content_hash) throw std::invalid_argument("content-derived shard names are unsupported; supply an explicit shard_version");
    if (!version_token(options.shard_version)) throw std::invalid_argument("shard_version must be an explicit local filename token");
    if (!options.compress && !options.fallback_to_uncompressed) throw std::invalid_argument("disabled compression requires explicit uncompressed fallback");
    const auto found = plan.files.find("catalog.json");
    if (found == plan.files.end()) throw std::invalid_argument("compressed plan requires catalog.json");
    auto manifest = Json::parse(found->second, nullptr, false);
    if (!manifest.is_object() || manifest.value("format", string{}) != "cx-catalog-observation-shards/1" ||
        manifest.value("metadataOnly", Json(false)) != true || manifest.value("consumptionAllowed", Json(true)) != false ||
        !manifest.contains("shards") || !manifest.at("shards").is_array() || manifest.value("compression", string{}) != "none")
        throw std::invalid_argument("compression requires an uncompressed metadata-only observation plan");
    CatalogShardPlan result; Json shards = Json::array(); std::set<string> consumed{"catalog.json"};
    std::size_t uncompressed = 0, compressed = 0, stored = 0; bool any_gzip = false;
    for (auto shard : manifest.at("shards")) {
        catalog_read_detail::require_string(shard, "path");
        const auto original = shard.at("path").get<string>();
        static_cast<void>(catalog_read_detail::relative_path(shard.at("path"), "compressed shard"));
        if (original.find('\\') != string::npos || original.find(':') != string::npos || !consumed.insert(original).second || shard.value("compression", string{}) != "none")
            throw std::invalid_argument("input shard path/encoding is unsupported");
        const auto input = plan.files.find(original);
        if (input == plan.files.end() || catalog_read_detail::unsigned_field(shard, "uncompressedBytes") != input->second.size())
            throw std::invalid_argument("input shard bytes do not match their declared plan");
        static_cast<void>(catalog_read_detail::unsigned_field(shard, "recordCount"));
        const auto& raw = input->second; add(uncompressed, raw.size());
        string encoded;
        if (options.compress && !raw.empty()) encoded = options.compressor ? options.compressor(raw) : encode_catalog_gzip(raw);
        bool gzip = options.compress && !encoded.empty();
        if (gzip && options.require_smaller_output && encoded.size() >= raw.size()) gzip = false;
        if (!gzip && !options.fallback_to_uncompressed) throw std::runtime_error("requested gzip shard could not be emitted");
        if (gzip) {
            const auto output = original + "." + options.shard_version + ".gz";
            if (!result.files.emplace(output, encoded).second) throw std::invalid_argument("compressed shard filename conflict");
            shard["path"] = output; shard["compression"] = "gzip"; shard["compressedBytes"] = encoded.size();
            add(compressed, encoded.size()); add(stored, encoded.size()); any_gzip = true;
        } else {
            if (!result.files.emplace(original, raw).second) throw std::invalid_argument("uncompressed fallback filename conflict");
            shard["compression"] = "none"; shard.erase("compressedBytes"); add(stored, raw.size());
        }
        shards.push_back(std::move(shard));
    }
    for (const auto& [name, bytes] : plan.files) if (!consumed.contains(name)) {
        static_cast<void>(catalog_read_detail::relative_path(Json(name), "auxiliary metadata"));
        if (!result.files.emplace(name, bytes).second) throw std::invalid_argument("auxiliary metadata filename conflict");
    }
    manifest["compression"] = any_gzip ? "gzip" : "none"; manifest["shards"] = std::move(shards);
    manifest["uncompressedBytes"] = uncompressed; manifest["compressedBytes"] = compressed; manifest["storedBytes"] = stored;
    result.files.emplace("catalog.json", manifest.dump() + "\n"); return result;
}
CatalogShardPlan compress_catalog_shard_plan(const Catalog& catalog, const ShardPlanOptions& shard_options, const CompressedShardPlanOptions& options) {
    if (!shard_options.observation_records) throw std::invalid_argument("compressed publication requires explicit observation_records");
    return compress_catalog_shard_plan(plan_catalog_shards(catalog, shard_options), options);
}
}
