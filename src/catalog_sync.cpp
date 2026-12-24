// SPDX-License-Identifier: Apache-2.0

#include "catalog_flow.hpp"
#include "upstream.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <set>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace cx::upstream_native {
namespace {

struct StagingGuard {
    Path dir;
    bool active = false;

    StagingGuard(const StagingGuard &) = delete;
    StagingGuard &operator=(const StagingGuard &) = delete;
    explicit StagingGuard(Path d) : dir(std::move(d)), active(!dir.empty()) {}
    ~StagingGuard() {
        if (active) {
            std::error_code ec;
            fs::remove_all(dir, ec);
        }
    }
};

struct ShardSpec {
    string rel_path;
    std::size_t declared_bytes = 0;
    bool has_declared_bytes = false;
};

char ascii_lower(unsigned char c) {
    return static_cast<char>(std::tolower(c));
}

string to_lower_ascii(const string &s) {
    string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(ascii_lower(c));
    }
    return out;
}

bool has_control_or_nul(const string &s) {
    for (unsigned char c : s) {
        if (c < 0x20 || c == 0x7f) {
            return true;
        }
    }
    return false;
}

bool is_scheme_char(unsigned char c, bool first) {
    if (first) {
        return std::isalpha(c) != 0;
    }
    return std::isalnum(c) != 0 || c == '+' || c == '-' || c == '.';
}

// Returns lowercase URI scheme when source begins with "<scheme>:" (scheme len >= 2
// so Windows drive prefixes like "C:" are not treated as URI schemes).
string extract_uri_scheme(const string &source) {
    const auto colon = source.find(':');
    if (colon == string::npos || colon < 2) {
        return {};
    }
    for (std::size_t i = 0; i < colon; ++i) {
        if (!is_scheme_char(static_cast<unsigned char>(source[i]), i == 0)) {
            return {};
        }
    }
    return to_lower_ascii(source.substr(0, colon));
}

string normalize_https_base_url(const string &source) {
    if (has_control_or_nul(source)) {
        fail("catalog.sync.url", "catalog URL contains control characters");
    }
    for (unsigned char c : source) {
        if (std::isspace(c) != 0) {
            fail("catalog.sync.url", "catalog URL contains whitespace");
        }
    }
    if (source.size() < 8 || to_lower_ascii(source.substr(0, 8)) != "https://") {
        fail("catalog.sync.url", "remote catalog source must begin with https://");
    }
    if (source.find('?') != string::npos || source.find('#') != string::npos) {
        fail("catalog.sync.url", "catalog base URL must not contain query or fragment");
    }
    if (source.find('\\') != string::npos) {
        fail("catalog.sync.url", "catalog URL must not contain backslashes");
    }

    const std::size_t auth_begin = 8;
    const std::size_t slash_pos = source.find('/', auth_begin);
    const string authority = slash_pos == string::npos
        ? source.substr(auth_begin)
        : source.substr(auth_begin, slash_pos - auth_begin);
    if (authority.empty()) {
        fail("catalog.sync.url", "catalog URL missing host authority");
    }
    if (authority.find('@') != string::npos) {
        fail("catalog.sync.credentials", "credentials are not permitted in catalog URL");
    }

    auto check_port = [](const string &port_str) {
        if (port_str.empty() || port_str.size() > 5) {
            fail("catalog.sync.url", "invalid port in catalog URL");
        }
        unsigned long port_val = 0;
        for (unsigned char c : port_str) {
            if (std::isdigit(c) == 0) {
                fail("catalog.sync.url", "non-numeric port in catalog URL");
            }
            port_val = port_val * 10u + static_cast<unsigned long>(c - '0');
        }
        if (port_val == 0 || port_val > 65535ul) {
            fail("catalog.sync.url", "port out of range in catalog URL");
        }
    };

    if (authority.front() == '[') {
        const auto close = authority.find(']');
        if (close == string::npos || close <= 1) {
            fail("catalog.sync.url", "malformed IPv6 host in catalog URL");
        }
        if (close + 1 < authority.size()) {
            if (authority[close + 1] != ':') {
                fail("catalog.sync.url", "malformed authority after IPv6 host");
            }
            check_port(authority.substr(close + 2));
        }
    } else {
        const auto colon = authority.find(':');
        if (colon != string::npos) {
            if (colon == 0 || authority.find(':', colon + 1) != string::npos) {
                fail("catalog.sync.url", "malformed host:port in catalog URL");
            }
            check_port(authority.substr(colon + 1));
        }
    }

    string normalized = "https://" + source.substr(auth_begin);
    while (normalized.size() > 8 && normalized.back() == '/') {
        normalized.pop_back();
    }
    return normalized;
}

bool is_windows_reserved_stem(const string &segment) {
    const auto dot = segment.find('.');
    const string stem = to_lower_ascii(dot == string::npos ? segment : segment.substr(0, dot));
    if (stem == "con" || stem == "prn" || stem == "aux" || stem == "nul") {
        return true;
    }
    if (stem.size() == 4 && (stem.rfind("com", 0) == 0 || stem.rfind("lpt", 0) == 0)) {
        const char d = stem[3];
        if (d >= '1' && d <= '9') {
            return true;
        }
    }
    return false;
}

std::vector<string> validate_shard_reference(const string &ref, std::size_t max_depth) {
    if (ref.empty()) {
        fail("catalog.sync.shard", "empty shard reference");
    }
    if (has_control_or_nul(ref)) {
        fail("catalog.sync.shard", "control character in shard reference");
    }
    for (unsigned char c : ref) {
        if (std::isspace(c) != 0) {
            fail("catalog.sync.shard", "whitespace not permitted in shard reference");
        }
        if (c == '?' || c == '#') {
            fail("catalog.sync.shard", "query or fragment not permitted in shard reference");
        }
        if (c == '@') {
            fail("catalog.sync.credentials", "credentials not permitted in shard reference");
        }
        if (c == ':') {
            fail("catalog.sync.shard", "scheme or drive prefix not permitted in shard reference");
        }
        if (c == '\\') {
            fail("catalog.sync.shard", "backslash not permitted in shard reference");
        }
        if (c == '%') {
            fail("catalog.sync.shard", "percent-encoding not permitted in shard reference");
        }
    }
    if (ref.front() == '/' || ref.back() == '/') {
        fail("catalog.sync.shard", "shard reference must be a relative file path: " + ref);
    }

    std::vector<string> segments;
    std::size_t start = 0;
    while (start <= ref.size()) {
        const std::size_t slash = ref.find('/', start);
        const string seg = slash == string::npos
            ? ref.substr(start)
            : ref.substr(start, slash - start);
        if (seg.empty()) {
            fail("catalog.sync.shard", "empty path segment in shard reference: " + ref);
        }
        if (seg == "." || seg == "..") {
            fail("catalog.sync.shard", "traversal segment not permitted in shard reference: " + ref);
        }
        if (seg.back() == '.' || seg.back() == ' ') {
            fail("catalog.sync.shard", "invalid trailing character in shard segment: " + ref);
        }
        if (is_windows_reserved_stem(seg)) {
            fail("catalog.sync.shard", "reserved device name in shard reference: " + ref);
        }
        segments.push_back(seg);
        if (segments.size() > max_depth) {
            fail("catalog.sync.bounds", "shard path depth exceeds Bounds::max_depth: " + ref);
        }
        if (slash == string::npos) {
            break;
        }
        start = slash + 1;
    }

    if (ref == "manifest.json") {
        fail("catalog.sync.shard", "shard reference cannot overwrite manifest.json");
    }
    return segments;
}

Path create_owned_staging(const Path &store) {
    if (store.empty()) {
        fail("catalog.sync.store", "catalog store path cannot be empty");
    }
    std::error_code ec;
    auto st = fs::symlink_status(store, ec);
    if (ec && ec != std::errc::no_such_file_or_directory) {
        fail("catalog.sync.store", "cannot inspect catalog store: " + u8(store));
    }
    if (st.type() == fs::file_type::not_found) {
        fs::create_directories(store, ec);
        if (ec) {
            fail("catalog.sync.store", "cannot create catalog store: " + u8(store));
        }
        st = fs::symlink_status(store, ec);
        if (ec) {
            fail("catalog.sync.store", "cannot verify catalog store: " + u8(store));
        }
    }
    if (st.type() != fs::file_type::directory || fs::is_symlink(st)) {
        fail("catalog.sync.reparse",
             "catalog store must be a real directory (refusing reparse/non-directory): " + u8(store));
    }

    static std::atomic<std::uint64_t> counter{0};
    const auto ticks = static_cast<std::uint64_t>(
        std::chrono::steady_clock::now().time_since_epoch().count());

    for (int attempt = 0; attempt < 64; ++attempt) {
        const std::uint64_t seq = counter.fetch_add(1, std::memory_order_relaxed);
        const string name = ".sync-staging-" + std::to_string(ticks) + "-" + std::to_string(seq);
        Path candidate = store / path(name);
        if (fs::create_directory(candidate, ec)) {
            const auto cand_st = fs::symlink_status(candidate, ec);
            if (!ec && cand_st.type() == fs::file_type::directory && !fs::is_symlink(cand_st)) {
                return candidate;
            }
            std::error_code rm_ec;
            fs::remove_all(candidate, rm_ec);
            fail("catalog.sync.reparse", "staging directory failed reparse verification: " + u8(candidate));
        }
        if (ec && ec != std::errc::file_exists) {
            fail("catalog.sync.staging", "cannot create staging directory: " + ec.message());
        }
    }
    fail("catalog.sync.staging", "unable to allocate unique staging directory under store");
}

Path prepare_staging_write_path(const Path &staging_dir, const std::vector<string> &segments) {
    if (segments.empty()) {
        fail("catalog.sync.path", "empty relative staging path");
    }

    std::error_code ec;
    const auto root_st = fs::symlink_status(staging_dir, ec);
    if (ec || root_st.type() != fs::file_type::directory || fs::is_symlink(root_st)) {
        fail("catalog.sync.reparse", "staging root is not a real directory: " + u8(staging_dir));
    }

    Path cur = staging_dir;
    for (std::size_t i = 0; i + 1 < segments.size(); ++i) {
        cur /= path(segments[i]);
        auto st = fs::symlink_status(cur, ec);
        if (ec && ec != std::errc::no_such_file_or_directory) {
            fail("catalog.sync.path", "cannot inspect staging subdirectory: " + u8(cur));
        }
        if (st.type() == fs::file_type::not_found) {
            if (!fs::create_directory(cur, ec) && ec) {
                fail("catalog.sync.path", "cannot create staging subdirectory: " + u8(cur));
            }
            st = fs::symlink_status(cur, ec);
            if (ec) {
                fail("catalog.sync.path", "cannot verify staging subdirectory: " + u8(cur));
            }
        }
        if (st.type() != fs::file_type::directory || fs::is_symlink(st)) {
            fail("catalog.sync.reparse", "refusing non-directory or reparse component: " + u8(cur));
        }
    }

    const Path target = cur / path(segments.back());
    const Path lex_rel = target.lexically_relative(staging_dir);
    if (lex_rel.empty() || !lex_rel.is_relative() || *lex_rel.begin() == path("..")) {
        fail("catalog.sync.path", "staging target escapes staging root: " + u8(target));
    }

    const Path canon_root = fs::canonical(staging_dir, ec);
    if (ec) {
        fail("catalog.sync.path", "cannot canonicalize staging root: " + u8(staging_dir));
    }
    const Path canon_parent = fs::canonical(target.parent_path(), ec);
    if (ec) {
        fail("catalog.sync.path", "cannot canonicalize staging parent: " + u8(target.parent_path()));
    }
    const Path canon_rel = canon_parent.lexically_relative(canon_root);
    if (canon_rel.empty() || !canon_rel.is_relative() || *canon_rel.begin() == path("..")) {
        fail("catalog.sync.reparse", "canonical parent escapes staging root: " + u8(target));
    }

    const auto target_st = fs::symlink_status(target, ec);
    if (ec && ec != std::errc::no_such_file_or_directory) {
        fail("catalog.sync.path", "cannot inspect staging target: " + u8(target));
    }
    if (target_st.type() != fs::file_type::not_found) {
        fail("catalog.sync.reparse", "refusing to overwrite existing or reparse target: " + u8(target));
    }

    return target;
}

std::size_t verify_downloaded_regular_file(const Path &p, std::size_t max_file_bytes,
                                         const string &label) {
    std::error_code ec;
    const auto st = fs::symlink_status(p, ec);
    if (ec || st.type() != fs::file_type::regular || fs::is_symlink(st)) {
        fail("catalog.sync.reparse", label + " is not a regular file (refusing reparse): " + u8(p));
    }
    const auto raw_size = fs::file_size(p, ec);
    if (ec) {
        fail("catalog.sync.io", "cannot read size of " + label + ": " + u8(p));
    }
    if (raw_size > max_file_bytes || raw_size > std::numeric_limits<std::size_t>::max()) {
        fail("catalog.sync.bounds", label + " exceeds byte limit: " + u8(p));
    }
    return static_cast<std::size_t>(raw_size);
}

std::size_t add_bounded(std::size_t acc, std::size_t delta, std::size_t limit,
                        const string &code, const string &msg) {
    if (acc > limit || delta > limit - acc) {
        fail(code, msg);
    }
    return acc + delta;
}

string read_bounded_manifest(const Path &p, std::size_t max_bytes) {
    const std::size_t fsz = verify_downloaded_regular_file(p, max_bytes, "staged manifest");
    if (fsz == 0) {
        fail("catalog.sync.manifest", "staged manifest is empty: " + u8(p));
    }
    std::ifstream in(p, std::ios::binary);
    if (!in) {
        fail("catalog.sync.manifest", "cannot open staged manifest: " + u8(p));
    }
    string content;
    content.reserve(fsz);
    char buf[8192];
    while (in.read(buf, sizeof(buf)) || in.gcount() > 0) {
        const auto got = static_cast<std::size_t>(in.gcount());
        if (got > max_bytes - content.size()) {
            fail("catalog.sync.bounds", "staged manifest exceeded max_manifest_bytes while reading");
        }
        content.append(buf, got);
    }
    if (in.bad()) {
        fail("catalog.sync.manifest", "I/O error reading staged manifest: " + u8(p));
    }
    if (content.empty()) {
        fail("catalog.sync.manifest", "staged manifest is empty: " + u8(p));
    }
    return content;
}

void check_json_depth(const Json &v, std::size_t max_depth, std::size_t depth = 0) {
    if (depth > max_depth) {
        fail("catalog.sync.bounds", "manifest JSON nesting exceeds Bounds::max_depth");
    }
    if (v.is_object()) {
        for (const auto &item : v.items()) {
            check_json_depth(item.value(), max_depth, depth + 1);
        }
    } else if (v.is_array()) {
        for (const auto &elem : v) {
            check_json_depth(elem, max_depth, depth + 1);
        }
    }
}

bool read_size_field(const Json &obj, const char *key, std::size_t &out) {
    if (!obj.contains(key) || obj[key].is_null()) {
        return false;
    }
    const Json &v = obj[key];
    if (v.is_number_unsigned()) {
        const auto raw = v.get<std::uint64_t>();
        if (raw > std::numeric_limits<std::size_t>::max()) {
            fail("catalog.sync.bounds", string("numeric field overflows size_t: ") + key);
        }
        out = static_cast<std::size_t>(raw);
        return true;
    }
    if (v.is_number_integer()) {
        const auto raw = v.get<std::int64_t>();
        if (raw < 0) {
            fail("catalog.sync.manifest", string("negative value not permitted for: ") + key);
        }
        const auto uraw = static_cast<std::uint64_t>(raw);
        if (uraw > std::numeric_limits<std::size_t>::max()) {
            fail("catalog.sync.bounds", string("numeric field overflows size_t: ") + key);
        }
        out = static_cast<std::size_t>(uraw);
        return true;
    }
    fail("catalog.sync.manifest", string("expected non-negative integer for: ") + key);
}

ShardSpec parse_shard_entry(const Json &entry, const Bounds &bounds,
                            std::size_t &declared_expanded_total,
                            std::size_t &declared_records_total) {
    ShardSpec spec;
    if (entry.is_string()) {
        spec.rel_path = entry.get<string>();
        return spec;
    }
    if (!entry.is_object()) {
        fail("catalog.sync.manifest", "shard entry must be a relative path string or object");
    }

    static constexpr const char *kRefKeys[] = {
        "path", "file", "relative_path", "href", "uri", "url"
    };
    bool found_path = false;
    for (const char *key : kRefKeys) {
        if (!entry.contains(key) || entry[key].is_null()) {
            continue;
        }
        if (!entry[key].is_string()) {
            fail("catalog.sync.manifest", string("shard reference field must be a string: ") + key);
        }
        const string val = entry[key].get<string>();
        validate_shard_reference(val, bounds.max_depth);
        if (!found_path) {
            spec.rel_path = val;
            found_path = true;
        }
    }
    if (!found_path) {
        fail("catalog.sync.manifest", "shard object missing relative path");
    }

    std::size_t bytes_val = 0;
    if (read_size_field(entry, "bytes", bytes_val) || read_size_field(entry, "size", bytes_val)) {
        if (bytes_val > bounds.max_shard_bytes) {
            fail("catalog.sync.bounds", "declared shard bytes exceed Bounds::max_shard_bytes: " + spec.rel_path);
        }
        spec.declared_bytes = bytes_val;
        spec.has_declared_bytes = true;
    }

    std::size_t expanded_val = 0;
    if (read_size_field(entry, "expanded_bytes", expanded_val) ||
        read_size_field(entry, "uncompressed_bytes", expanded_val)) {
        declared_expanded_total = add_bounded(
            declared_expanded_total, expanded_val, bounds.max_expanded_bytes,
            "catalog.sync.bounds", "declared expanded bytes exceed Bounds::max_expanded_bytes");
    }

    std::size_t records_val = 0;
    if (read_size_field(entry, "records", records_val) ||
        read_size_field(entry, "record_count", records_val)) {
        declared_records_total = add_bounded(
            declared_records_total, records_val, bounds.max_records,
            "catalog.sync.bounds", "declared record count exceeds Bounds::max_records");
    }

    return spec;
}

std::vector<ShardSpec> extract_manifest_shards(const Json &manifest, const Bounds &bounds,
                                               std::size_t manifest_size) {
    if (manifest.contains("metadata_only") && !manifest["metadata_only"].is_boolean()) {
        fail("catalog.sync.manifest", "manifest metadata_only field must be a boolean");
    }
    if (manifest.contains("records") && manifest["records"].is_array()) {
        if (manifest["records"].size() > bounds.max_records) {
            fail("catalog.sync.bounds", "inline manifest records exceed Bounds::max_records");
        }
    }

    std::vector<ShardSpec> shards;
    if (!manifest.contains("shards") || manifest["shards"].is_null()) {
        return shards;
    }

    std::size_t declared_total = manifest_size;
    std::size_t declared_expanded = 0;
    std::size_t declared_records = 0;
    std::set<string> seen_paths;

    const Json &raw_shards = manifest["shards"];
    auto push_entry = [&](const Json &entry) {
        ShardSpec spec = parse_shard_entry(entry, bounds, declared_expanded, declared_records);
        validate_shard_reference(spec.rel_path, bounds.max_depth);
        if (!seen_paths.insert(spec.rel_path).second) {
            fail("catalog.sync.manifest", "duplicate shard path in manifest: " + spec.rel_path);
        }
        if (spec.has_declared_bytes) {
            declared_total = add_bounded(
                declared_total, spec.declared_bytes, bounds.max_total_bytes,
                "catalog.sync.bounds", "declared catalog bytes exceed Bounds::max_total_bytes");
        }
        shards.push_back(std::move(spec));
    };

    if (raw_shards.is_array()) {
        for (const auto &entry : raw_shards) {
            push_entry(entry);
        }
    } else if (raw_shards.is_object()) {
        for (const auto &item : raw_shards.items()) {
            push_entry(item.value());
        }
    } else {
        fail("catalog.sync.manifest", "manifest shards field must be an array or object");
    }

    return shards;
}

void preserve_catalog_metadata(Json &report, const Json &manifest, const string &source,
                               const string &transport, bool offline) {
    if (!report.is_object()) {
        return;
    }
    if (manifest.is_object()) {
        if (manifest.contains("snapshot") && !report.contains("snapshot")) {
            report["snapshot"] = manifest["snapshot"];
        }
        if (manifest.contains("coverage") && !report.contains("coverage")) {
            report["coverage"] = manifest["coverage"];
        }
        if (manifest.contains("metadata_only") && !report.contains("metadata_only")) {
            report["metadata_only"] = manifest["metadata_only"];
        }
    }
    report["source"] = source;
    report["transport"] = transport;
    report["offline"] = offline;
}

} // namespace

Json sync_catalog(const string &source, const Path &store, const SyncOptions &opt) {
    if (source.empty()) {
        fail("catalog.sync.source", "catalog source cannot be empty");
    }
    if (has_control_or_nul(source)) {
        fail("catalog.sync.source", "catalog source contains control characters");
    }
    if (store.empty()) {
        fail("catalog.sync.store", "catalog store path cannot be empty");
    }
    if (opt.bounds.max_manifest_bytes == 0 || opt.bounds.max_total_bytes == 0) {
        fail("catalog.sync.bounds", "catalog byte bounds must be positive");
    }

    std::error_code store_ec;
    const auto store_st = fs::symlink_status(store, store_ec);
    if (store_ec && store_ec != std::errc::no_such_file_or_directory) {
        fail("catalog.sync.store", "cannot inspect catalog store: " + u8(store));
    }
    if (store_st.type() != fs::file_type::not_found &&
        (store_st.type() != fs::file_type::directory || fs::is_symlink(store_st))) {
        fail("catalog.sync.reparse",
             "catalog store must be a real directory (refusing reparse/non-directory): " + u8(store));
    }

    const string scheme = extract_uri_scheme(source);
    if (scheme.empty()) {
        const Path local_source = path(source);
        std::error_code src_ec;
        if (!fs::exists(local_source, src_ec) || src_ec ||
            !fs::is_directory(local_source, src_ec) || src_ec) {
            fail("catalog.sync.source", "local catalog directory not found: " + source);
        }
        Json report = import_catalog(local_source, store, StoreOptions{opt.bounds, opt.replace});
        preserve_catalog_metadata(report, Json::object(), source, "local", opt.offline);
        return report;
    }

    if (scheme != "https") {
        fail("catalog.sync.scheme", "unsupported catalog source scheme (expected https:// or local directory): " + source);
    }
    if (opt.offline) {
        fail("catalog.sync.offline", "refusing network catalog sync in offline mode: " + source);
    }

    const string base_url = normalize_https_base_url(source);

    StagingGuard staging(create_owned_staging(store));

    const Path manifest_dest = prepare_staging_write_path(staging.dir, {"manifest.json"});
    const string manifest_url = base_url + "/manifest.json";
    download({manifest_url}, manifest_dest, "");

    std::size_t total_bytes = verify_downloaded_regular_file(
        manifest_dest, opt.bounds.max_manifest_bytes, "staged manifest");
    if (total_bytes > opt.bounds.max_total_bytes) {
        fail("catalog.sync.bounds", "manifest size exceeds Bounds::max_total_bytes");
    }

    const string manifest_text = read_bounded_manifest(manifest_dest, opt.bounds.max_manifest_bytes);
    Json manifest;
    try {
        manifest = Json::parse(manifest_text);
    } catch (const Json::parse_error &e) {
        fail("catalog.sync.manifest", string("invalid manifest JSON: ") + e.what());
    }
    if (!manifest.is_object()) {
        fail("catalog.sync.manifest", "catalog manifest root must be a JSON object");
    }
    check_json_depth(manifest, opt.bounds.max_depth);

    const std::vector<ShardSpec> shards = extract_manifest_shards(manifest, opt.bounds, total_bytes);
    for (const ShardSpec &shard : shards) {
        const std::vector<string> segments = validate_shard_reference(shard.rel_path, opt.bounds.max_depth);
        const Path shard_dest = prepare_staging_write_path(staging.dir, segments);
        const string shard_url = base_url + "/" + shard.rel_path;
        download({shard_url}, shard_dest, "");

        const std::size_t shard_bytes = verify_downloaded_regular_file(
            shard_dest, opt.bounds.max_shard_bytes, "staged shard " + shard.rel_path);
        total_bytes = add_bounded(
            total_bytes, shard_bytes, opt.bounds.max_total_bytes,
            "catalog.sync.bounds", "downloaded catalog bytes exceed Bounds::max_total_bytes");
    }

    Json report = import_catalog(staging.dir, store, StoreOptions{opt.bounds, opt.replace});
    preserve_catalog_metadata(report, manifest, source, "https", opt.offline);
    if (report.is_object()) {
        report["manifest_bytes"] = manifest_text.size();
        report["shard_count"] = shards.size();
        report["total_bytes"] = total_bytes;
    }
    return report;
}

} // namespace cx::upstream_native
