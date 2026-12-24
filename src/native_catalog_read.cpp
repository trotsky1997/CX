// SPDX-License-Identifier: Apache-2.0
#include "native_catalog.hpp"
#include "native_catalog_extensions.hpp"
#include "catalog_read_detail.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>

namespace cx::upstream_native {
namespace catalog_read_detail {

[[noreturn]] void catalog_error(const char *code, const std::string &message) {
    cx::fail(code, message);
}

std::string read_bounded(const Path &file, std::size_t limit, const char *what) {
    std::ifstream in(file, std::ios::binary);
    if (!in) catalog_error("catalog_io", std::string("cannot open ") + what);

    std::string data;
    std::array<char, 8192> chunk{};
    while (in) {
        in.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
        const auto got = in.gcount();
        if (got > 0) {
            const auto n = static_cast<std::size_t>(got);
            if (data.size() > limit || n > limit - data.size())
                catalog_error("catalog_limit", std::string(what) + " exceeds its byte limit");
            data.append(chunk.data(), n);
        }
    }
    if (!in.eof()) catalog_error("catalog_io", std::string("failed while reading ") + what);
    return data;
}

bool has_parent_component(const Path &p) {
    for (const auto &part : p) if (part == Path("..")) return true;
    return false;
}

Path relative_path(const Json &value, const char *what) {
    if (!value.is_string()) catalog_error("catalog_schema", std::string(what) + " path must be a string");
    const auto rel = Path(value.get<std::string>());
    if (rel.empty() || rel.is_absolute() || rel.has_root_name() || rel.has_root_directory() || has_parent_component(rel))
        catalog_error("catalog_path", std::string(what) + " path must be a contained relative path");
    return rel;
}

Path checked_file(const Path &root, const Json &value, const char *what) {
    const auto rel = relative_path(value, what);
    Path current = root;
    for (const auto &part : rel) {
        if (part == Path(".")) continue;
        current /= part;
        std::error_code ec;
        const auto st = std::filesystem::symlink_status(current, ec);
        if (ec || std::filesystem::is_symlink(st))
            catalog_error("catalog_path", std::string(what) + " path contains a missing or linked component");
    }
    std::error_code ec;
    const auto st = std::filesystem::symlink_status(current, ec);
    if (ec || !std::filesystem::is_regular_file(st))
        catalog_error("catalog_path", std::string(what) + " path is not a regular file");
    return current;
}

std::size_t json_depth(const Json &j, std::size_t depth, std::size_t limit) {
    if (depth > limit) catalog_error("catalog_limit", "JSON nesting exceeds the configured depth limit");
    std::size_t deepest = depth;
    if (j.is_object()) {
        for (auto it = j.begin(); it != j.end(); ++it)
            deepest = std::max(deepest, json_depth(it.value(), depth + 1, limit));
    } else if (j.is_array()) {
        for (const auto &item : j) deepest = std::max(deepest, json_depth(item, depth + 1, limit));
    }
    return deepest;
}

Json parse_json(const std::string &s, const char *what, std::size_t max_depth) {
    try {
        auto j = Json::parse(s);
        json_depth(j, 0, max_depth);
        return j;
    } catch (const cx::internal::Failure &) {
        throw;
    } catch (const std::exception &) {
        catalog_error("catalog_json", std::string("malformed JSON in ") + what);
    }
}

std::size_t unsigned_field(const Json &j, const char *field) {
    if (!j.is_object() || !j.contains(field) || !j[field].is_number_unsigned())
        catalog_error("catalog_schema", std::string("invalid or missing numeric field: ") + field);
    const auto n = j[field].get<std::uint64_t>();
    if (n > std::numeric_limits<std::size_t>::max())
        catalog_error("catalog_schema", std::string("numeric field is out of range: ") + field);
    return static_cast<std::size_t>(n);
}

void require_string(const Json &j, const char *field) {
    if (!j.is_object() || !j.contains(field) || !j[field].is_string())
        catalog_error("catalog_schema", std::string("invalid or missing string field: ") + field);
}

void record_shape(const Json& record) {
    if (!record.is_object() || record.value("format", std::string()) != "cx-upstream-record/1")
        catalog_error("catalog_record", "shard contains a record with an unsupported format");
    require_string(record, "id");
    require_string(record, "recordSha256");
    if (!record.contains("identity") || !record["identity"].is_object() ||
        !record.contains("package") || !record["package"].is_object())
        catalog_error("catalog_record", "wrapped record is missing identity or package metadata");
}
bool observation_catalog(const Json& manifest) {
    if (!manifest.is_object()) catalog_error("catalog_schema", "catalog manifest must be an object");
    const auto format = manifest.value("format", std::string{});
    if (format == "cx-upstream-catalog/1") return false;
    if (format != "cx-catalog-observation-shards/1") catalog_error("catalog_format", "unsupported local catalog shard format");
    if (!manifest.contains("metadataOnly") || manifest.at("metadataOnly") != true || !manifest.contains("consumptionAllowed") || manifest.at("consumptionAllowed") != false)
        catalog_error("catalog_observation", "observation manifest must explicitly declare metadata-only and no consumption permission");
    return true;
}
void observation_record_shape(const Json& record) {
    if (!record.is_object() || record.value("format", std::string{}) != "cx-upstream-record/1" || record.value("capability", std::string{}) != "metadata-only")
        catalog_error("catalog_observation", "observation shards contain only explicit metadata-only records");
    require_string(record, "id");
    if (record.at("id").get_ref<const std::string&>().empty() || !record.contains("identity") || !record.at("identity").is_object() ||
        !record.contains("package") || !record.at("package").is_object()) catalog_error("catalog_observation", "observation requires its explicit identity and package metadata");
    for (const char* field : {"provider", "registry", "name", "version"}) require_string(record.at("identity"), field);
    for (const char* field : {"consumptionAllowed", "resolverAuthorized"}) if (record.contains(field) && record.at(field) != false)
        catalog_error("catalog_observation", "observation records cannot grant consumption or resolver authorization");
    if (record.contains("observed")) {
        const auto& observed = record.at("observed");
        if (!observed.is_object() || observed.value("resolverAuthorized", Json(false)) != false || observed.value("metadataOnly", Json(true)) != true)
            catalog_error("catalog_observation", "an observation cannot authorize resolver/material consumption");
    }
}
} // namespace catalog_read_detail
using namespace catalog_read_detail;

Catalog load_catalog(const Path &input_root, const Bounds &bounds) {
    std::error_code ec;
    const auto root = std::filesystem::canonical(input_root, ec);
    if (ec || !std::filesystem::is_directory(root))
        catalog_error("catalog_path", "catalog root is not an accessible directory");

    if (!std::filesystem::exists(root / "catalog.json", ec) && !ec &&
        std::filesystem::exists(root / "ingest.json", ec) && !ec)
        return load_ingest_catalog(root, bounds);
    const Path manifest_path = checked_file(root, Json("catalog.json"), "manifest");
    const auto manifest_bytes = read_bounded(manifest_path, bounds.max_manifest_bytes, "catalog manifest");
    auto manifest = parse_json(manifest_bytes, "catalog manifest", bounds.max_depth);
    if (!manifest.is_object() || !manifest.contains("format") || !manifest["format"].is_string())
        catalog_error("catalog_schema", "catalog manifest has no format identifier");
    const bool observations = observation_catalog(manifest);
    if (!manifest.contains("compression") || !manifest["compression"].is_string() ||
        (manifest["compression"] != "none" && manifest["compression"] != "gzip"))
        catalog_error("catalog_compression", "unsupported catalog compression");
    if (!manifest.contains("shards") || !manifest["shards"].is_array())
        catalog_error("catalog_schema", "catalog shards must be an array");

    Catalog result;
    result.root = root;
    result.manifest = manifest;
    result.records = Json::array();
    result.coverage = manifest.value("coverage", Json::object());
    result.issues = manifest.value("collectionIssues", Json::array());
    if (!result.issues.is_array()) catalog_error("catalog_schema", "collection issues must be an array");
    if (!result.coverage.is_object()) catalog_error("catalog_schema", "catalog coverage must be an object");

    std::size_t total_bytes = manifest_bytes.size();
    std::size_t record_total = 0;
    for (const auto &shard : manifest["shards"]) {
        if (!shard.is_object()) catalog_error("catalog_schema", "each shard entry must be an object");
        require_string(shard, "path");
        require_string(shard, "compression");
        if (shard["compression"] != "none" && shard["compression"] != "gzip")
            catalog_error("catalog_compression", "unsupported shard compression");
        const auto declared_count = unsigned_field(shard, "recordCount");
        const auto declared_size = unsigned_field(shard, "uncompressedBytes");
        const Path file = checked_file(root, shard["path"], "shard");
        const auto remaining_total = bounds.max_total_bytes >= total_bytes ? bounds.max_total_bytes - total_bytes : 0;
        const auto allowance = std::min(bounds.max_shard_bytes, remaining_total);
        auto bytes = read_bounded(file, allowance, "catalog shard");
        total_bytes += bytes.size();
        if (shard["compression"] == "gzip") {
            const auto expanded_budget = bounds.max_total_bytes >= total_bytes
                ? bounds.max_total_bytes - total_bytes : 0;
            bytes = decode_catalog_gzip(bytes, std::min(bounds.max_expanded_bytes, expanded_budget));
            total_bytes += bytes.size();
        }
        if (bytes.size() != declared_size)
            catalog_error("catalog_size", "shard byte count does not match its manifest declaration");

        std::size_t shard_records = 0;
        std::size_t pos = 0;
        while (pos < bytes.size()) {
            const auto end = bytes.find('\n', pos);
            const auto stop = end == std::string::npos ? bytes.size() : end;
            auto line = std::string_view(bytes).substr(pos, stop - pos);
            if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
            if (!line.empty()) {
                auto record = parse_json(std::string(line), "catalog record", bounds.max_depth);
                if (observations) observation_record_shape(record); else record_shape(record);
                if (++record_total > bounds.max_records)
                    catalog_error("catalog_limit", "catalog exceeds the configured record limit");
                ++shard_records;
                result.records.push_back(std::move(record));
            }
            if (end == std::string::npos) break;
            pos = end + 1;
        }
        if (shard_records != declared_count)
            catalog_error("catalog_count", "shard record count does not match its manifest declaration");
    }
    return result;
}

} // namespace cx::upstream_native
