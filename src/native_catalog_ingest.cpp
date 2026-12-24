// SPDX-License-Identifier: Apache-2.0
#include "native_catalog_extensions.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_set>
#include <utility>
#include <vector>

namespace cx::upstream_native {
namespace {

[[noreturn]] void fail_ingest(const char *code, const std::string &msg) {
    cx::fail(code, msg);
}

bool is_lower_hex(std::string_view value) {
    for (unsigned char ch : value) {
        const bool digit = (ch >= '0' && ch <= '9');
        const bool hex = (ch >= 'a' && ch <= 'f');
        if (!digit && !hex) {
            return false;
        }
    }
    return true;
}

bool is_valid_source_id(std::string_view id) {
    if (id.empty() || id.size() > 128) {
        return false;
    }
    const auto first = static_cast<unsigned char>(id.front());
    if (!((first >= 'a' && first <= 'z') || (first >= '0' && first <= '9'))) {
        return false;
    }
    for (std::size_t i = 1; i < id.size(); ++i) {
        const auto ch = static_cast<unsigned char>(id[i]);
        const bool ok = (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') ||
                        ch == '.' || ch == '_' || ch == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

bool is_valid_sha256_hex(std::string_view value) {
    return value.size() == 64 && is_lower_hex(value);
}

bool is_valid_git_oid_hex(std::string_view value) {
    return (value.size() == 40 || value.size() == 64) && is_lower_hex(value);
}

bool read_bounded_u64(const Json &value, std::uint64_t min_val, std::uint64_t max_val,
                      std::uint64_t &out) {
    if (!value.is_number_integer()) {
        return false;
    }
    if (value.is_number_unsigned()) {
        const auto v = value.get<std::uint64_t>();
        if (v < min_val || v > max_val) {
            return false;
        }
        out = v;
        return true;
    }
    const auto sv = value.get<std::int64_t>();
    if (sv < 0) {
        return false;
    }
    const auto v = static_cast<std::uint64_t>(sv);
    if (v < min_val || v > max_val) {
        return false;
    }
    out = v;
    return true;
}

std::string require_bounded_string(const Json &obj, std::string_view key,
                                   std::size_t min_len, std::size_t max_len,
                                   std::string_view context) {
    const std::string k(key);
    auto it = obj.find(k);
    if (it == obj.end() || !it->is_string()) {
        fail_ingest("ingest.schema", std::string(context) + ": missing or non-string '" + k + "'");
    }
    const std::string &val = it->get_ref<const std::string &>();
    if (val.size() < min_len || val.size() > max_len) {
        fail_ingest("ingest.schema", std::string(context) + ": invalid length for '" + k + "'");
    }
    return val;
}

void validate_optional_string(const Json &obj, std::string_view key,
                              std::size_t min_len, std::size_t max_len,
                              std::string_view context) {
    const std::string k(key);
    auto it = obj.find(k);
    if (it == obj.end()) {
        return;
    }
    if (!it->is_string()) {
        fail_ingest("ingest.schema", std::string(context) + ": '" + k + "' must be a string");
    }
    const std::string &val = it->get_ref<const std::string &>();
    if (val.size() < min_len || val.size() > max_len) {
        fail_ingest("ingest.schema", std::string(context) + ": invalid length for '" + k + "'");
    }
}

void reject_unknown_keys(const Json &obj, const std::unordered_set<std::string_view> &allowed,
                         std::string_view context) {
    for (auto it = obj.begin(); it != obj.end(); ++it) {
        if (allowed.find(it.key()) == allowed.end()) {
            fail_ingest("ingest.schema",
                        std::string(context) + ": unexpected property '" + it.key() + "'");
        }
    }
}

void validate_json_depth(std::string_view text, std::size_t max_depth, std::string_view what) {
    if (max_depth == 0) {
        fail_ingest("ingest.bounds", std::string(what) + ": max_depth must be > 0");
    }
    std::size_t depth = 0;
    bool in_string = false;
    bool escape = false;
    for (char ch : text) {
        if (in_string) {
            if (escape) {
                escape = false;
            } else if (ch == '\\') {
                escape = true;
            } else if (ch == '"') {
                in_string = false;
            }
            continue;
        }
        if (ch == '"') {
            in_string = true;
        } else if (ch == '{' || ch == '[') {
            ++depth;
            if (depth > max_depth) {
                fail_ingest("ingest.bounds", std::string(what) + ": JSON depth exceeds max_depth");
            }
        } else if (ch == '}' || ch == ']') {
            if (depth > 0) {
                --depth;
            }
        }
    }
}

Json parse_bounded_json(std::string_view text, std::size_t max_depth, std::string_view what) {
    validate_json_depth(text, max_depth, what);
    try {
        return Json::parse(text.begin(), text.end());
    } catch (const Json::parse_error &err) {
        fail_ingest("ingest.json", std::string(what) + ": invalid JSON: " + err.what());
    }
}

std::vector<std::string> split_and_validate_rel_path(std::string_view rel) {
    if (rel.empty() || rel.size() > 1024) {
        fail_ingest("ingest.path", "relative path must be 1..1024 bytes");
    }
    if (rel.front() == '/' || rel.back() == '/') {
        fail_ingest("ingest.path", "relative path cannot start or end with '/': " + std::string(rel));
    }
    for (unsigned char ch : rel) {
        if (ch < 0x20 || ch == 0x7f || ch == '\\' || ch == ':') {
            fail_ingest("ingest.path", "unsafe character in relative path: " + std::string(rel));
        }
    }
    std::vector<std::string> segments;
    std::size_t start = 0;
    while (start <= rel.size()) {
        const std::size_t slash = rel.find('/', start);
        const std::size_t len = (slash == std::string_view::npos) ? (rel.size() - start) : (slash - start);
        const std::string_view seg = rel.substr(start, len);
        if (seg.empty() || seg == "." || seg == "..") {
            fail_ingest("ingest.path", "unsafe segment in relative path: " + std::string(rel));
        }
        segments.emplace_back(seg);
        if (slash == std::string_view::npos) {
            break;
        }
        start = slash + 1;
    }
    if (segments.empty()) {
        fail_ingest("ingest.path", "empty relative path");
    }
    return segments;
}

Path resolve_safe_regular_file(const Path &base_dir, std::string_view rel_str) {
    const std::vector<std::string> segments = split_and_validate_rel_path(rel_str);
    Path cur = base_dir;
    std::error_code ec;
    for (std::size_t i = 0; i < segments.size(); ++i) {
        cur /= path(segments[i]);
        const auto st = std::filesystem::symlink_status(cur, ec);
        if (ec || !std::filesystem::exists(st)) {
            fail_ingest("ingest.io", "missing ingest input file: " + u8(cur));
        }
        if (std::filesystem::is_symlink(st)) {
            fail_ingest("ingest.link", "symbolic links are forbidden in ingest paths: " + u8(cur));
        }
        if (i + 1 < segments.size()) {
            if (!std::filesystem::is_directory(st)) {
                fail_ingest("ingest.io", "non-directory intermediate path component: " + u8(cur));
            }
        } else {
            if (!std::filesystem::is_regular_file(st)) {
                fail_ingest("ingest.io", "ingest input must be a regular file: " + u8(cur));
            }
        }
    }
    return cur;
}

std::string read_bounded_regular_file(const Path &file_path, std::size_t max_bytes,
                                      std::string_view label) {
    std::error_code ec;
    const auto st = std::filesystem::symlink_status(file_path, ec);
    if (ec || !std::filesystem::exists(st)) {
        fail_ingest("ingest.io", std::string(label) + " does not exist: " + u8(file_path));
    }
    if (std::filesystem::is_symlink(st)) {
        fail_ingest("ingest.link", std::string(label) + " cannot be a symbolic link: " + u8(file_path));
    }
    if (!std::filesystem::is_regular_file(st)) {
        fail_ingest("ingest.io", std::string(label) + " must be a regular file: " + u8(file_path));
    }

    const std::uintmax_t declared_size = std::filesystem::file_size(file_path, ec);
    if (ec) {
        fail_ingest("ingest.io", "failed to stat " + std::string(label) + ": " + u8(file_path));
    }
    if (declared_size > static_cast<std::uintmax_t>(max_bytes)) {
        fail_ingest("ingest.bounds", std::string(label) + " exceeds byte bound: " + u8(file_path));
    }

    std::ifstream in(file_path, std::ios::binary);
    if (!in.is_open()) {
        fail_ingest("ingest.io", "failed to open " + std::string(label) + ": " + u8(file_path));
    }

    std::string out;
    out.reserve(static_cast<std::size_t>(declared_size));
    char buf[65536];
    while (in) {
        in.read(buf, sizeof(buf));
        const std::streamsize got = in.gcount();
        if (got > 0) {
            const auto ugot = static_cast<std::size_t>(got);
            if (ugot > max_bytes - out.size()) {
                fail_ingest("ingest.bounds",
                            std::string(label) + " grew past byte bound while reading: " + u8(file_path));
            }
            out.append(buf, ugot);
        }
    }
    if (in.bad()) {
        fail_ingest("ingest.io", "read error on " + std::string(label) + ": " + u8(file_path));
    }
    return out;
}

struct EffectiveBounds {
    std::size_t max_manifest_bytes;
    std::size_t max_input_file_bytes;
    std::size_t max_expanded_bytes;
    std::size_t max_total_bytes;
    std::size_t max_record_bytes;
    std::size_t max_total_records;
    std::size_t max_shard_count;
    std::size_t max_depth;
    bool has_manifest_bounds = false;
};

struct IngestSourceMeta {
    std::string id;
    std::string provider;
    std::string registry;
    Json snapshot;
    Json coverage;
    std::vector<std::string> files;
};

EffectiveBounds validate_ingest_manifest(const Json &manifest, std::size_t manifest_byte_size,
                                           const Bounds &caller_bounds, std::string &compression_mode,
                                           std::vector<IngestSourceMeta> &sources_out) {
    if (!manifest.is_object()) {
        fail_ingest("ingest.schema", "ingest manifest root must be a JSON object");
    }
    static const std::unordered_set<std::string_view> kRootKeys = {
        "format", "schema", "compression", "sharding", "bounds", "sources"};
    reject_unknown_keys(manifest, kRootKeys, "manifest");

    const std::string format = require_bounded_string(manifest, "format", 1, 64, "manifest");
    if (format != "cx-upstream-ingest/1") {
        fail_ingest("ingest.schema", "unsupported ingest format: " + format);
    }
    auto schema_it = manifest.find("schema");
    if (schema_it == manifest.end() || !schema_it->is_number_integer() ||
        schema_it->is_boolean() || schema_it->get<std::int64_t>() != 1) {
        fail_ingest("ingest.schema", "ingest manifest schema must equal 1");
    }

    compression_mode.clear();
    if (auto comp_it = manifest.find("compression"); comp_it != manifest.end()) {
        if (!comp_it->is_string()) {
            fail_ingest("ingest.schema", "manifest compression must be a string");
        }
        compression_mode = comp_it->get<std::string>();
        if (compression_mode != "none" && compression_mode != "gzip") {
            fail_ingest("ingest.schema", "unsupported manifest compression: " + compression_mode);
        }
    }

    if (auto shard_it = manifest.find("sharding"); shard_it != manifest.end()) {
        if (!shard_it->is_object()) {
            fail_ingest("ingest.schema", "manifest sharding must be an object");
        }
        static const std::unordered_set<std::string_view> kShardingKeys = {
            "maxRecordsPerShard", "maxUncompressedShardBytes"};
        reject_unknown_keys(*shard_it, kShardingKeys, "manifest.sharding");
        if (auto it = shard_it->find("maxRecordsPerShard"); it != shard_it->end()) {
            std::uint64_t v = 0;
            if (!read_bounded_u64(*it, 1, 200000, v)) {
                fail_ingest("ingest.schema", "invalid sharding.maxRecordsPerShard");
            }
        }
        if (auto it = shard_it->find("maxUncompressedShardBytes"); it != shard_it->end()) {
            std::uint64_t v = 0;
            if (!read_bounded_u64(*it, 1024, 134217728, v)) {
                fail_ingest("ingest.schema", "invalid sharding.maxUncompressedShardBytes");
            }
        }
    }

    EffectiveBounds eff{};
    eff.max_manifest_bytes = caller_bounds.max_manifest_bytes;
    eff.max_input_file_bytes = caller_bounds.max_shard_bytes;
    eff.max_expanded_bytes = caller_bounds.max_expanded_bytes;
    eff.max_total_bytes = caller_bounds.max_total_bytes;
    eff.max_record_bytes = std::max<std::size_t>(caller_bounds.max_expanded_bytes, caller_bounds.max_shard_bytes);
    eff.max_total_records = caller_bounds.max_records;
    eff.max_shard_count = 65536;
    eff.max_depth = caller_bounds.max_depth;

    if (auto b_it = manifest.find("bounds"); b_it != manifest.end()) {
        if (!b_it->is_object()) {
            fail_ingest("ingest.schema", "manifest bounds must be an object");
        }
        eff.has_manifest_bounds = true;
        static const std::unordered_set<std::string_view> kBoundKeys = {
            "maxInputFileBytes", "maxRecordBytes", "maxTotalRecords", "maxShardCount",
            "maxManifestBytes"};
        reject_unknown_keys(*b_it, kBoundKeys, "manifest.bounds");

        std::uint64_t v = 0;
        if (auto it = b_it->find("maxManifestBytes"); it != b_it->end()) {
            if (!read_bounded_u64(*it, 1024, 67108864, v)) {
                fail_ingest("ingest.schema", "invalid bounds.maxManifestBytes");
            }
            eff.max_manifest_bytes = std::min<std::size_t>(eff.max_manifest_bytes, static_cast<std::size_t>(v));
            if (manifest_byte_size > eff.max_manifest_bytes) {
                fail_ingest("ingest.bounds", "manifest exceeds bounds.maxManifestBytes");
            }
        }
        if (auto it = b_it->find("maxInputFileBytes"); it != b_it->end()) {
            if (!read_bounded_u64(*it, 128, 536870912, v)) {
                fail_ingest("ingest.schema", "invalid bounds.maxInputFileBytes");
            }
            eff.max_input_file_bytes = std::min<std::size_t>(eff.max_input_file_bytes, static_cast<std::size_t>(v));
        }
        if (auto it = b_it->find("maxRecordBytes"); it != b_it->end()) {
            if (!read_bounded_u64(*it, 256, 16777216, v)) {
                fail_ingest("ingest.schema", "invalid bounds.maxRecordBytes");
            }
            eff.max_record_bytes = std::min<std::size_t>(eff.max_record_bytes, static_cast<std::size_t>(v));
        }
        if (auto it = b_it->find("maxTotalRecords"); it != b_it->end()) {
            if (!read_bounded_u64(*it, 1, 10000000, v)) {
                fail_ingest("ingest.schema", "invalid bounds.maxTotalRecords");
            }
            eff.max_total_records = std::min<std::size_t>(eff.max_total_records, static_cast<std::size_t>(v));
        }
        if (auto it = b_it->find("maxShardCount"); it != b_it->end()) {
            if (!read_bounded_u64(*it, 1, 65536, v)) {
                fail_ingest("ingest.schema", "invalid bounds.maxShardCount");
            }
            eff.max_shard_count = static_cast<std::size_t>(v);
        }
    }

    auto src_it = manifest.find("sources");
    if (src_it == manifest.end() || !src_it->is_array() || src_it->empty() || src_it->size() > 4096) {
        fail_ingest("ingest.schema", "manifest.sources must be an array of 1..4096 items");
    }

    std::unordered_set<std::string> seen_source_ids;
    sources_out.reserve(src_it->size());

    for (std::size_t idx = 0; idx < src_it->size(); ++idx) {
        const Json &src = (*src_it)[idx];
        const std::string ctx = "manifest.sources[" + std::to_string(idx) + "]";
        if (!src.is_object()) {
            fail_ingest("ingest.schema", ctx + " must be an object");
        }
        static const std::unordered_set<std::string_view> kSourceKeys = {
            "id", "provider", "registry", "snapshot", "coverage", "files"};
        reject_unknown_keys(src, kSourceKeys, ctx);

        IngestSourceMeta meta;
        meta.id = require_bounded_string(src, "id", 1, 128, ctx);
        if (!is_valid_source_id(meta.id)) {
            fail_ingest("ingest.schema", ctx + ".id fails pattern: " + meta.id);
        }
        if (!seen_source_ids.insert(meta.id).second) {
            fail_ingest("ingest.schema", "duplicate ingest source id: " + meta.id);
        }
        meta.provider = require_bounded_string(src, "provider", 1, 64, ctx);
        meta.registry = require_bounded_string(src, "registry", 1, 64, ctx);

        auto snap_it = src.find("snapshot");
        if (snap_it == src.end() || !snap_it->is_object()) {
            fail_ingest("ingest.schema", ctx + ".snapshot must be an object");
        }
        const Json &snap = *snap_it;
        const std::string snap_ctx = ctx + ".snapshot";
        const std::string transport = require_bounded_string(snap, "transport", 1, 32, snap_ctx);
        if (transport != "installed" && transport != "snapshot" && transport != "git" &&
            transport != "https" && transport != "export") {
            fail_ingest("ingest.schema", snap_ctx + ": invalid transport '" + transport + "'");
        }
        const bool has_marker = snap.contains("commit") || snap.contains("snapshotSha256") ||
                                snap.contains("revision") || snap.contains("exportId");
        if (!has_marker) {
            fail_ingest("ingest.schema",
                        snap_ctx + ": requires one of commit, snapshotSha256, revision, or exportId");
        }
        if (auto c_it = snap.find("commit"); c_it != snap.end()) {
            if (!c_it->is_string() || !is_valid_git_oid_hex(c_it->get_ref<const std::string &>())) {
                fail_ingest("ingest.schema", snap_ctx + ".commit must be 40 or 64 lowercase hex chars");
            }
        }
        if (auto s_it = snap.find("snapshotSha256"); s_it != snap.end()) {
            if (!s_it->is_string() || !is_valid_sha256_hex(s_it->get_ref<const std::string &>())) {
                fail_ingest("ingest.schema", snap_ctx + ".snapshotSha256 must be 64 lowercase hex chars");
            }
        }
        validate_optional_string(snap, "revision", 1, 256, snap_ctx);
        validate_optional_string(snap, "exportId", 1, 256, snap_ctx);
        validate_optional_string(snap, "url", 1, 2048, snap_ctx);
        validate_optional_string(snap, "ref", 1, 256, snap_ctx);
        validate_optional_string(snap, "channel", 1, 256, snap_ctx);
        validate_optional_string(snap, "subdir", 1, 128, snap_ctx);
        validate_optional_string(snap, "adapterVersion", 1, 128, snap_ctx);
        meta.snapshot = snap;

        auto cov_it = src.find("coverage");
        if (cov_it == src.end() || !cov_it->is_object()) {
            fail_ingest("ingest.schema", ctx + ".coverage must be an object");
        }
        const Json &cov = *cov_it;
        const std::string cov_ctx = ctx + ".coverage";
        static const std::unordered_set<std::string_view> kCoverageKeys = {
            "status",         "scope",         "currentCatalog",  "historicalVersions",
            "targets",        "requestedScope", "actualScope",    "truncated",
            "expectedRecords", "expectedPackages", "gaps",         "errors"};
        reject_unknown_keys(cov, kCoverageKeys, cov_ctx);

        const std::string cov_status = require_bounded_string(cov, "status", 1, 32, cov_ctx);
        if (cov_status != "complete" && cov_status != "partial" &&
            cov_status != "blocked" && cov_status != "sample") {
            fail_ingest("ingest.schema", cov_ctx + ": invalid status '" + cov_status + "'");
        }
        const std::string cov_scope = require_bounded_string(cov, "scope", 1, 64, cov_ctx);
        if (cov_scope != "current" && cov_scope != "history" && cov_scope != "targets" &&
            cov_scope != "current-and-history" && cov_scope != "subset") {
            fail_ingest("ingest.schema", cov_ctx + ": invalid scope '" + cov_scope + "'");
        }
        if (!cov.contains("currentCatalog") || !cov["currentCatalog"].is_boolean()) {
            fail_ingest("ingest.schema", cov_ctx + ".currentCatalog must be a boolean");
        }
        if (!cov.contains("historicalVersions") || !cov["historicalVersions"].is_boolean()) {
            fail_ingest("ingest.schema", cov_ctx + ".historicalVersions must be a boolean");
        }
        if (!cov.contains("truncated") || !cov["truncated"].is_boolean()) {
            fail_ingest("ingest.schema", cov_ctx + ".truncated must be a boolean");
        }
        auto targets_it = cov.find("targets");
        if (targets_it == cov.end() || !targets_it->is_array() || targets_it->size() > 256) {
            fail_ingest("ingest.schema", cov_ctx + ".targets must be an array of <= 256 items");
        }
        for (const auto &t : *targets_it) {
            if (!t.is_string() || t.get_ref<const std::string &>().empty() ||
                t.get_ref<const std::string &>().size() > 128) {
                fail_ingest("ingest.schema", cov_ctx + ".targets items must be 1..128 byte strings");
            }
        }
        validate_optional_string(cov, "requestedScope", 1, 1024, cov_ctx);
        validate_optional_string(cov, "actualScope", 1, 1024, cov_ctx);
        if (auto er_it = cov.find("expectedRecords"); er_it != cov.end()) {
            std::uint64_t unused = 0;
            if (!read_bounded_u64(*er_it, 0, std::numeric_limits<std::uint64_t>::max(), unused)) {
                fail_ingest("ingest.schema", cov_ctx + ".expectedRecords must be a non-negative integer");
            }
        }
        if (auto ep_it = cov.find("expectedPackages"); ep_it != cov.end()) {
            std::uint64_t unused = 0;
            if (!read_bounded_u64(*ep_it, 0, std::numeric_limits<std::uint64_t>::max(), unused)) {
                fail_ingest("ingest.schema", cov_ctx + ".expectedPackages must be a non-negative integer");
            }
        }
        for (std::string_view arr_key : {"gaps", "errors"}) {
            if (auto a_it = cov.find(std::string(arr_key)); a_it != cov.end()) {
                if (!a_it->is_array() || a_it->size() > 1024) {
                    fail_ingest("ingest.schema",
                                cov_ctx + "." + std::string(arr_key) + " must be an array of <= 1024 items");
                }
                for (const auto &item : *a_it) {
                    if (!item.is_string() || item.get_ref<const std::string &>().empty() ||
                        item.get_ref<const std::string &>().size() > 2048) {
                        fail_ingest("ingest.schema",
                                    cov_ctx + "." + std::string(arr_key) + " items must be 1..2048 byte strings");
                    }
                }
            }
        }
        meta.coverage = cov;

        auto files_it = src.find("files");
        if (files_it == src.end() || !files_it->is_array() || files_it->size() > 4096) {
            fail_ingest("ingest.schema", ctx + ".files must be an array of <= 4096 items");
        }
        std::unordered_set<std::string> seen_files;
        meta.files.reserve(files_it->size());
        for (const auto &f : *files_it) {
            if (!f.is_string()) {
                fail_ingest("ingest.schema", ctx + ".files entries must be strings");
            }
            const std::string &fstr = f.get_ref<const std::string &>();
            (void)split_and_validate_rel_path(fstr);
            if (!seen_files.insert(fstr).second) {
                fail_ingest("ingest.schema", ctx + ".files contains duplicate path: " + fstr);
            }
            meta.files.push_back(fstr);
        }

        sources_out.push_back(std::move(meta));
    }

    return eff;
}

std::string json_string_or_empty(const Json &obj, std::string_view key) {
    if (!obj.is_object()) {
        return {};
    }
    auto it = obj.find(std::string(key));
    if (it == obj.end() || it->is_null()) {
        return {};
    }
    if (it->is_string()) {
        return it->get<std::string>();
    }
    if (it->is_number_integer() && !it->is_boolean()) {
        return std::to_string(it->get<std::int64_t>());
    }
    return {};
}

std::string build_snapshot_label(const std::vector<IngestSourceMeta> &sources) {
    auto first_marker = [](const Json &snap) -> std::string {
        for (const char *k : {"commit", "snapshotSha256", "revision", "exportId"}) {
            auto it = snap.find(k);
            if (it != snap.end() && it->is_string()) {
                const std::string &v = it->get_ref<const std::string &>();
                if (!v.empty()) {
                    return v.size() > 16 ? v.substr(0, 16) : v;
                }
            }
        }
        return "observed";
    };
    if (sources.size() == 1) {
        return "ingest:" + sources[0].id + "@" + first_marker(sources[0].snapshot);
    }
    std::string label = "ingest:" + std::to_string(sources.size()) + ":";
    const std::size_t shown = std::min<std::size_t>(sources.size(), 3);
    for (std::size_t i = 0; i < shown; ++i) {
        if (i > 0) {
            label += ",";
        }
        label += sources[i].id + "@" + first_marker(sources[i].snapshot);
    }
    if (sources.size() > shown) {
        label += "+...";
    }
    return label;
}

Json normalize_ingest_record(const Json &raw, const IngestSourceMeta &source,
                             std::size_t source_ordinal) {
    if (!raw.is_object()) {
        fail_ingest("ingest.record", "JSONL record must be a JSON object");
    }
    const std::string fmt = json_string_or_empty(raw, "format");

    Json record;
    Json pkg;
    Json existing_identity = Json::object();
    std::string observed_id;
    Json source_ids = Json::array();

    if (fmt == "cx-package/1") {
        pkg = raw;
        observed_id = json_string_or_empty(pkg, "id");
        record = Json::object();
    } else if (fmt == "cx-upstream-record/1") {
        auto pkg_it = raw.find("package");
        if (pkg_it == raw.end() || !pkg_it->is_object()) {
            fail_ingest("ingest.record", "cx-upstream-record/1 requires an object 'package'");
        }
        pkg = *pkg_it;
        const std::string pkg_fmt = json_string_or_empty(pkg, "format");
        if (!pkg_fmt.empty() && pkg_fmt != "cx-package/1") {
            fail_ingest("ingest.record", "nested package format must be cx-package/1, got: " + pkg_fmt);
        }
        if (pkg_fmt.empty()) {
            pkg["format"] = "cx-package/1";
        }
        record = raw;
        observed_id = json_string_or_empty(raw, "id");
        if (observed_id.empty()) {
            observed_id = json_string_or_empty(pkg, "id");
        }
        if (auto id_it = raw.find("identity"); id_it != raw.end()) {
            if (!id_it->is_object()) {
                fail_ingest("ingest.record", "cx-upstream-record/1 identity must be an object");
            }
            existing_identity = *id_it;
        }
        if (auto sids_it = raw.find("sourceIds"); sids_it != raw.end()) {
            if (!sids_it->is_array()) {
                fail_ingest("ingest.record", "cx-upstream-record/1 sourceIds must be an array");
            }
            for (const auto &s : *sids_it) {
                if (!s.is_string() || s.get_ref<const std::string &>().empty()) {
                    fail_ingest("ingest.record", "cx-upstream-record/1 sourceIds must contain non-empty strings");
                }
                source_ids.push_back(s);
            }
        }
    } else {
        fail_ingest("ingest.record",
                    "unsupported ingest record format (expected cx-package/1 or cx-upstream-record/1): " + fmt);
    }

    std::string pkg_provider = json_string_or_empty(existing_identity, "provider");
    if (pkg_provider.empty()) {
        pkg_provider = json_string_or_empty(pkg, "provider");
    }
    if (pkg_provider.empty()) {
        pkg_provider = source.provider;
    }
    if (json_string_or_empty(pkg, "provider").empty()) {
        pkg["provider"] = pkg_provider;
    }

    std::string pkg_registry = json_string_or_empty(existing_identity, "registry");
    if (pkg_registry.empty()) {
        pkg_registry = json_string_or_empty(pkg, "registry");
    }
    if (pkg_registry.empty()) {
        pkg_registry = source.registry;
    }
    if (json_string_or_empty(pkg, "registry").empty()) {
        pkg["registry"] = pkg_registry;
    }

    std::string pkg_name = json_string_or_empty(existing_identity, "name");
    if (pkg_name.empty()) {
        pkg_name = json_string_or_empty(pkg, "name");
    }
    if (pkg_name.empty()) {
        fail_ingest("ingest.record", "ingest record missing package name");
    }

    std::string pkg_version = json_string_or_empty(existing_identity, "version");
    if (pkg_version.empty()) {
        pkg_version = json_string_or_empty(pkg, "version");
    }

    std::string pkg_revision = json_string_or_empty(existing_identity, "revision");
    if (pkg_revision.empty()) {
        pkg_revision = json_string_or_empty(pkg, "revision");
    }

    std::string pkg_variant = json_string_or_empty(existing_identity, "variant");
    if (pkg_variant.empty()) {
        pkg_variant = json_string_or_empty(pkg, "variant");
    }

    Json identity = existing_identity;
    identity["provider"] = pkg_provider;
    identity["registry"] = pkg_registry;
    identity["name"] = pkg_name;
    identity["version"] = pkg_version;
    identity["revision"] = pkg_revision;
    identity["variant"] = pkg_variant;

    bool has_source_id = false;
    for (const auto &s : source_ids) {
        if (s.get_ref<const std::string &>() == source.id) {
            has_source_id = true;
            break;
        }
    }
    if (!has_source_id) {
        source_ids.push_back(source.id);
    }

    // Documented local ordinal ID when no original record/package ID was observed.
    const std::string final_id =
        observed_id.empty() ? ("ingest:" + source.id + ":" + std::to_string(source_ordinal)) : observed_id;

    record["format"] = "cx-upstream-record/1";
    record["id"] = final_id;
    record["sourceIds"] = std::move(source_ids);
    record["identity"] = std::move(identity);
    // Force metadata-only, non-consuming observation regardless of raw input attributes.
    record["capability"] = "metadata-only";
    record["package"] = std::move(pkg);
    return record;
}

bool ends_with(std::string_view value, std::string_view suffix) {
    return value.size() >= suffix.size() &&
           value.substr(value.size() - suffix.size()) == suffix;
}

std::pair<Path, Path> resolve_ingest_paths(const Path &input_path) {
    std::error_code ec;
    const auto st = std::filesystem::symlink_status(input_path, ec);
    if (ec || !std::filesystem::exists(st)) {
        fail_ingest("ingest.io", "ingest path does not exist: " + u8(input_path));
    }
    if (std::filesystem::is_symlink(st)) {
        fail_ingest("ingest.link", "ingest path cannot be a symbolic link: " + u8(input_path));
    }
    if (std::filesystem::is_regular_file(st)) {
        Path root_dir = input_path.parent_path();
        if (root_dir.empty()) {
            root_dir = Path(".");
        }
        return {root_dir.lexically_normal(), input_path};
    }
    if (!std::filesystem::is_directory(st)) {
        fail_ingest("ingest.io", "ingest path must be a directory or regular file: " + u8(input_path));
    }

    for (const char *candidate : {"ingest.json", "upstream-ingest.json", "cx-upstream-ingest.json",
                                  "manifest.json", "catalog.json"}) {
        Path candidate_path = input_path / candidate;
        const auto cst = std::filesystem::symlink_status(candidate_path, ec);
        if (ec && ec != std::errc::no_such_file_or_directory) {
            fail_ingest("ingest.io", "failed to inspect manifest candidate: " + u8(candidate_path));
        }
        if (!ec && std::filesystem::exists(cst)) {
            if (std::filesystem::is_symlink(cst)) {
                fail_ingest("ingest.link", "manifest cannot be a symbolic link: " + u8(candidate_path));
            }
            if (!std::filesystem::is_regular_file(cst)) {
                fail_ingest("ingest.io", "manifest must be a regular file: " + u8(candidate_path));
            }
            return {input_path.lexically_normal(), candidate_path};
        }
    }
    fail_ingest("ingest.io", "no cx-upstream-ingest/1 manifest found in directory: " + u8(input_path));
}

} // namespace

Catalog load_ingest_catalog(const Path &input_path, const Bounds &bounds) {
    if (bounds.max_depth == 0) {
        fail_ingest("ingest.bounds", "bounds.max_depth must be > 0");
    }

    const auto [root_dir, manifest_path] = resolve_ingest_paths(input_path);
    const std::string manifest_raw =
        read_bounded_regular_file(manifest_path, bounds.max_manifest_bytes, "ingest manifest");
    const Json raw_manifest = parse_bounded_json(manifest_raw, bounds.max_depth, "ingest manifest");

    std::string compression_mode;
    std::vector<IngestSourceMeta> sources;
    const EffectiveBounds eff =
        validate_ingest_manifest(raw_manifest, manifest_raw.size(), bounds, compression_mode, sources);

    std::size_t total_accounted_bytes = manifest_raw.size();
    if (total_accounted_bytes > eff.max_total_bytes) {
        fail_ingest("ingest.bounds", "manifest size exceeds bounds.max_total_bytes");
    }

    Catalog catalog;
    catalog.root = root_dir;
    catalog.records = Json::array();

    Json shards_json = Json::array();
    Json sources_json = Json::array();

    std::size_t total_shards = 0;
    std::size_t total_compressed_bytes = 0;
    std::size_t total_uncompressed_bytes = 0;

    bool any_partial = false;
    bool any_blocked = false;
    bool any_sample = false;
    bool all_blocked = true;
    bool all_sample = true;
    bool all_complete = true;
    bool any_truncated = false;
    bool all_current_catalog = true;
    bool any_historical_versions = false;
    bool all_have_expected_records = true;
    bool all_have_expected_packages = true;
    std::uint64_t sum_expected_records = 0;
    std::uint64_t sum_expected_packages = 0;
    std::size_t complete_count = 0;
    std::size_t partial_count = 0;
    std::size_t blocked_count = 0;
    std::size_t sample_count = 0;

    std::unordered_set<std::string> seen_targets;
    Json aggregated_targets = Json::array();
    Json aggregated_gaps = Json::array();
    Json aggregated_errors = Json::array();
    std::string shared_scope;
    bool mixed_scope = false;

    for (std::size_t s_idx = 0; s_idx < sources.size(); ++s_idx) {
        const IngestSourceMeta &src = sources[s_idx];
        std::size_t source_records = 0;
        std::size_t source_compressed_bytes = 0;
        std::size_t source_uncompressed_bytes = 0;

        for (const std::string &rel_file : src.files) {
            if (total_shards >= eff.max_shard_count) {
                fail_ingest("ingest.bounds", "input file count exceeds bounds.maxShardCount");
            }
            ++total_shards;

            const Path file_path = resolve_safe_regular_file(root_dir, rel_file);
            const std::string raw_bytes =
                read_bounded_regular_file(file_path, eff.max_input_file_bytes, "ingest data file");

            const bool use_gzip =
                compression_mode == "gzip" ||
                (compression_mode.empty() && ends_with(rel_file, ".gz"));

            const std::size_t remaining_total = eff.max_total_bytes - total_accounted_bytes;
            const std::size_t allowed_expanded = std::min(eff.max_expanded_bytes, remaining_total);

            std::string payload;
            if (use_gzip) {
                if (allowed_expanded == 0 && !raw_bytes.empty()) {
                    fail_ingest("ingest.bounds", "expanded data exceeds bounds.max_total_bytes");
                }
                payload = decode_catalog_gzip(raw_bytes, allowed_expanded);
                if (payload.size() > allowed_expanded) {
                    fail_ingest("ingest.bounds", "decoded gzip payload exceeds bounds");
                }
            } else {
                if (raw_bytes.size() > allowed_expanded) {
                    fail_ingest("ingest.bounds", "input file exceeds bounds.max_expanded_bytes / max_total_bytes");
                }
                payload = raw_bytes;
            }
            total_accounted_bytes += payload.size();

            std::size_t file_records = 0;
            std::size_t pos = 0;
            while (pos < payload.size()) {
                const std::size_t nl = payload.find('\n', pos);
                std::string_view line =
                    (nl == std::string::npos)
                        ? std::string_view(payload).substr(pos)
                        : std::string_view(payload).substr(pos, nl - pos);
                pos = (nl == std::string::npos) ? payload.size() : (nl + 1);

                if (!line.empty() && line.back() == '\r') {
                    line.remove_suffix(1);
                }
                bool only_ws = true;
                for (unsigned char ch : line) {
                    if (ch != ' ' && ch != '\t') {
                        only_ws = false;
                        break;
                    }
                }
                if (only_ws) {
                    continue;
                }

                if (line.size() > eff.max_record_bytes) {
                    fail_ingest("ingest.bounds", "JSONL record exceeds bounds.maxRecordBytes");
                }
                if (catalog.records.size() >= eff.max_total_records) {
                    fail_ingest("ingest.bounds", "record count exceeds bounds.max_records / maxTotalRecords");
                }

                const Json raw_rec = parse_bounded_json(line, eff.max_depth, "ingest JSONL record");
                ++source_records;
                ++file_records;
                catalog.records.push_back(normalize_ingest_record(raw_rec, src, source_records));
            }

            const std::size_t comp_bytes = raw_bytes.size();
            const std::size_t uncomp_bytes = payload.size();
            source_compressed_bytes += comp_bytes;
            source_uncompressed_bytes += uncomp_bytes;
            total_compressed_bytes += comp_bytes;
            total_uncompressed_bytes += uncomp_bytes;

            shards_json.push_back(Json{
                {"path", rel_file},
                {"sourceId", src.id},
                {"compression", use_gzip ? "gzip" : "none"},
                {"recordCount", file_records},
                {"compressedBytes", comp_bytes},
                {"uncompressedBytes", uncomp_bytes},
            });
        }

        Json src_entry = {
            {"id", src.id},
            {"provider", src.provider},
            {"registry", src.registry},
            {"snapshot", src.snapshot},
            {"coverage", src.coverage},
            {"files", src.files},
            {"recordCount", source_records},
            {"compressedBytes", source_compressed_bytes},
            {"uncompressedBytes", source_uncompressed_bytes},
        };
        sources_json.push_back(std::move(src_entry));

        const std::string &st = src.coverage["status"].get_ref<const std::string &>();
        if (st == "complete") {
            ++complete_count;
            all_blocked = false;
            all_sample = false;
        } else if (st == "partial") {
            ++partial_count;
            any_partial = true;
            all_complete = false;
            all_blocked = false;
            all_sample = false;
        } else if (st == "blocked") {
            ++blocked_count;
            any_blocked = true;
            all_complete = false;
            all_sample = false;
        } else if (st == "sample") {
            ++sample_count;
            any_sample = true;
            all_complete = false;
            all_blocked = false;
        }

        if (src.coverage["truncated"].get<bool>()) {
            any_truncated = true;
        }
        if (!src.coverage["currentCatalog"].get<bool>()) {
            all_current_catalog = false;
        }
        if (src.coverage["historicalVersions"].get<bool>()) {
            any_historical_versions = true;
        }

        const std::string &sc = src.coverage["scope"].get_ref<const std::string &>();
        if (s_idx == 0) {
            shared_scope = sc;
        } else if (sc != shared_scope) {
            mixed_scope = true;
        }

        for (const auto &t : src.coverage["targets"]) {
            const std::string &ts = t.get_ref<const std::string &>();
            if (seen_targets.insert(ts).second) {
                aggregated_targets.push_back(ts);
            }
        }
        if (auto g_it = src.coverage.find("gaps"); g_it != src.coverage.end()) {
            for (const auto &g : *g_it) {
                aggregated_gaps.push_back(g);
            }
        }
        if (auto e_it = src.coverage.find("errors"); e_it != src.coverage.end()) {
            for (const auto &err : *e_it) {
                aggregated_errors.push_back(err);
            }
        }

        if (auto er_it = src.coverage.find("expectedRecords"); er_it != src.coverage.end()) {
            const std::uint64_t expected = er_it->get<std::uint64_t>();
            sum_expected_records += expected;
            if (static_cast<std::uint64_t>(source_records) < expected) {
                any_truncated = true;
                any_partial = true;
                all_complete = false;
                aggregated_gaps.push_back(
                    "source '" + src.id + "' observed " + std::to_string(source_records) +
                    " records out of expected " + std::to_string(expected));
            }
        } else {
            all_have_expected_records = false;
        }

        if (auto ep_it = src.coverage.find("expectedPackages"); ep_it != src.coverage.end()) {
            sum_expected_packages += ep_it->get<std::uint64_t>();
        } else {
            all_have_expected_packages = false;
        }
    }

    std::string agg_status = "partial";
    if (all_complete && !any_truncated && !any_partial && !any_blocked && !any_sample) {
        agg_status = "complete";
    } else if (all_blocked && catalog.records.empty()) {
        agg_status = "blocked";
    } else if (all_sample && !any_blocked && !any_partial && !any_truncated) {
        agg_status = "sample";
    }

    std::string agg_scope = shared_scope;
    if (mixed_scope) {
        agg_scope = (all_current_catalog && any_historical_versions) ? "current-and-history" : "subset";
    }

    Json coverage = {
        {"status", agg_status},
        {"scope", agg_scope},
        {"currentCatalog", all_current_catalog},
        {"historicalVersions", any_historical_versions},
        {"targets", std::move(aggregated_targets)},
        {"truncated", any_truncated},
        {"observedRecords", catalog.records.size()},
        {"observedSources", sources.size()},
        {"gaps", std::move(aggregated_gaps)},
        {"errors", std::move(aggregated_errors)},
        {"capability", "metadata-only"},
        {"observationOnly", true},
        {"sourceStatuses",
         {
             {"complete", complete_count},
             {"partial", partial_count},
             {"blocked", blocked_count},
             {"sample", sample_count},
         }},
    };
    if (all_have_expected_records) {
        coverage["expectedRecords"] = sum_expected_records;
    }
    if (all_have_expected_packages) {
        coverage["expectedPackages"] = sum_expected_packages;
    }

    Json bounds_summary = {
        {"maxManifestBytes", eff.max_manifest_bytes},
        {"maxShardBytes", eff.max_input_file_bytes},
        {"maxExpandedBytes", eff.max_expanded_bytes},
        {"maxTotalBytes", eff.max_total_bytes},
        {"maxRecords", eff.max_total_records},
        {"maxRecordBytes", eff.max_record_bytes},
        {"maxShardCount", eff.max_shard_count},
        {"maxDepth", eff.max_depth},
        {"observedManifestBytes", manifest_raw.size()},
        {"observedCompressedBytes", total_compressed_bytes},
        {"observedUncompressedBytes", total_uncompressed_bytes},
        {"observedTotalAccountedBytes", total_accounted_bytes},
        {"observedRecords", catalog.records.size()},
        {"observedShards", total_shards},
    };
    if (eff.has_manifest_bounds) {
        bounds_summary["manifestDeclared"] = raw_manifest["bounds"];
    }

    Json manifest_out = {
        {"format", "cx-upstream-catalog/1"},
        {"ingestFormat", "cx-upstream-ingest/1"},
        {"ingestSchema", 1},
        {"manifestFile", u8(manifest_path.filename())},
        {"snapshotId", build_snapshot_label(sources)},
        {"capability", "metadata-only"},
        {"observationOnly", true},
        {"allowConsumption", false},
        {"sources", std::move(sources_json)},
        {"coverage", coverage},
        {"shards", std::move(shards_json)},
        {"bounds", std::move(bounds_summary)},
    };
    if (!compression_mode.empty()) {
        manifest_out["compression"] = compression_mode;
    }
    if (auto sh_it = raw_manifest.find("sharding"); sh_it != raw_manifest.end()) {
        manifest_out["sharding"] = *sh_it;
    }

    catalog.coverage = std::move(coverage);
    catalog.manifest = std::move(manifest_out);
    return catalog;
}

} // namespace cx::upstream_native
