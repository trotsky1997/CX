// SPDX-License-Identifier: Apache-2.0
#include "catalog_flow.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace cx::upstream_native {
namespace {

struct ValidatedPath {
    Path lexical;
    Path canonical;
};

struct TempDirGuard {
    Path dir;
    bool active = false;

    TempDirGuard() = default;
    TempDirGuard(const TempDirGuard&) = delete;
    TempDirGuard& operator=(const TempDirGuard&) = delete;

    ~TempDirGuard() {
        if (active && !dir.empty()) {
            std::error_code ec;
            fs::remove_all(dir, ec);
        }
    }
};

char ascii_upper(char ch) {
    if (ch >= 'a' && ch <= 'z') {
        return static_cast<char>(ch - ('a' - 'A'));
    }
    return ch;
}

char ascii_lower(char ch) {
    if (ch >= 'A' && ch <= 'Z') {
        return static_cast<char>(ch + ('a' - 'A'));
    }
    return ch;
}

bool ascii_iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (ascii_lower(a[i]) != ascii_lower(b[i])) {
            return false;
        }
    }
    return true;
}

bool segment_equals(const Path& a, const Path& b) {
#ifdef _WIN32
    return ascii_iequals(u8(a), u8(b));
#else
    return a == b;
#endif
}

Path strip_trailing_separators(Path p) {
    while (p.has_relative_path() && p.filename().empty()) {
        p = p.parent_path();
    }
    return p;
}

std::vector<Path> split_components(const Path& p) {
    std::vector<Path> parts;
    if (p.has_root_name()) {
        parts.push_back(p.root_name());
    }
    if (p.has_root_directory()) {
        parts.push_back(p.root_directory());
    }
    for (const auto& part : p.relative_path()) {
        if (part.empty() || part == ".") {
            continue;
        }
        parts.push_back(part);
    }
    return parts;
}

void ensure_not_symlink_or_reparse(const fs::file_status& st, const Path& p, bool require_dir, const string& err_code) {
    if (fs::is_symlink(st)) {
        fail("catalog_symlink_rejected", "symlink or reparse point is not allowed: " + u8(p));
    }
    if (require_dir) {
        if (st.type() != fs::file_type::directory) {
            fail(err_code, "expected ordinary directory at: " + u8(p));
        }
    } else {
        if (st.type() != fs::file_type::regular) {
            fail(err_code, "expected ordinary regular file at: " + u8(p));
        }
    }
}

ValidatedPath resolve_safe_dir(const Path& raw, bool must_exist, const string& err_code) {
    if (raw.empty()) {
        fail(err_code, "path must not be empty");
    }
    const Path trimmed = strip_trailing_separators(raw);
    if (trimmed.empty()) {
        fail(err_code, "path resolves to empty");
    }

    std::error_code ec;
    const Path abs = strip_trailing_separators(fs::absolute(trimmed, ec));
    if (ec) {
        fail(err_code, "failed to absolutize path: " + u8(trimmed));
    }

    Path cur = abs.root_path();
    if (!cur.empty()) {
        std::error_code root_ec;
        const fs::file_status root_st = fs::symlink_status(cur, root_ec);
        if (!root_ec && fs::is_symlink(root_st)) {
            fail("catalog_symlink_rejected", "root path is a symlink or reparse point: " + u8(cur));
        }
    }

    bool seen_missing = false;
    Path existing_prefix = cur;
    std::vector<Path> missing_tail;

    for (const auto& part : abs.relative_path()) {
        if (part.empty() || part == ".") {
            continue;
        }
        if (part == "..") {
            if (seen_missing) {
                fail(err_code, "ambiguous '..' component after missing directory: " + u8(trimmed));
            }
            if (cur == abs.root_path() || cur.empty()) {
                fail(err_code, "path traverses above filesystem root: " + u8(trimmed));
            }
            cur = cur.parent_path();
            existing_prefix = cur;
            continue;
        }

        cur /= part;
        if (!seen_missing) {
            std::error_code st_ec;
            const fs::file_status st = fs::symlink_status(cur, st_ec);
            if (st_ec == std::errc::no_such_file_or_directory) {
                if (must_exist) {
                    fail(err_code, "required directory does not exist: " + u8(cur));
                }
                seen_missing = true;
                missing_tail.push_back(part);
            } else if (st_ec) {
                fail(err_code, "failed inspecting directory: " + u8(cur));
            } else {
                ensure_not_symlink_or_reparse(st, cur, true, err_code);
                existing_prefix = cur;
            }
        } else {
            missing_tail.push_back(part);
        }
    }

    if (must_exist && seen_missing) {
        fail(err_code, "required directory does not exist: " + u8(abs));
    }

    Path canonical_existing;
    if (!existing_prefix.empty()) {
        canonical_existing = strip_trailing_separators(fs::canonical(existing_prefix, ec));
        if (ec) {
            fail(err_code, "failed canonicalizing existing path prefix: " + u8(existing_prefix));
        }
        std::error_code eq_ec;
        if (!fs::equivalent(existing_prefix, canonical_existing, eq_ec) || eq_ec) {
            fail(err_code, "path containment is ambiguous at: " + u8(existing_prefix));
        }
    }

    Path canonical_full = canonical_existing;
    for (const auto& tail : missing_tail) {
        canonical_full /= tail;
    }
    return ValidatedPath{cur, strip_trailing_separators(canonical_full)};
}

bool is_same_or_within(const Path& candidate, const Path& root) {
    const std::vector<Path> cand_parts = split_components(candidate);
    const std::vector<Path> root_parts = split_components(root);
    if (cand_parts.size() < root_parts.size() || root_parts.empty()) {
        return false;
    }
    for (std::size_t i = 0; i < root_parts.size(); ++i) {
        if (!segment_equals(cand_parts[i], root_parts[i])) {
            return false;
        }
    }
    return true;
}

void verify_relative_containment(const ValidatedPath& base, const ValidatedPath& target, const string& err_code) {
    // Ensure lexical and canonical forms remain aligned on existing prefixes (no hidden symlink escape).
    const std::vector<Path> lex_parts = split_components(target.lexical);
    const std::vector<Path> can_parts = split_components(target.canonical);
    if (lex_parts.size() != can_parts.size()) {
        fail(err_code, "ambiguous path containment for destination: " + u8(target.lexical));
    }
    for (std::size_t i = 0; i < lex_parts.size(); ++i) {
        if (!segment_equals(lex_parts[i], can_parts[i])) {
            fail(err_code, "destination resolves outside caller requested root: " + u8(target.lexical));
        }
    }
    if (is_same_or_within(target.canonical, base.canonical) || is_same_or_within(target.lexical, base.lexical)) {
        fail("catalog_invalid_destination", "destination must not be inside or equal to source catalog");
    }
    if (is_same_or_within(base.canonical, target.canonical) || is_same_or_within(base.lexical, target.lexical)) {
        fail("catalog_invalid_destination", "destination must not enclose source catalog");
    }
}

void check_json_depth(const Json& value, std::size_t max_depth, std::size_t depth = 1) {
    if (depth > max_depth) {
        fail("catalog_bounds_exceeded", "manifest JSON nesting exceeds max_depth");
    }
    if (value.is_array()) {
        for (const auto& item : value) {
            check_json_depth(item, max_depth, depth + 1);
        }
    } else if (value.is_object()) {
        for (const auto& entry : value.items()) {
            check_json_depth(entry.value(), max_depth, depth + 1);
        }
    }
}

std::pair<string, Json> extract_existing_snapshot(const Json& manifest) {
    if (manifest.contains("snapshot_id")) {
        const auto& sid = manifest.at("snapshot_id");
        if (sid.is_string() && !sid.get_ref<const string&>().empty()) {
            Json snap_val = sid;
            if (manifest.contains("snapshot") && !manifest.at("snapshot").is_null()) {
                snap_val = manifest.at("snapshot");
            }
            return {sid.get_ref<const string&>(), snap_val};
        }
    }
    if (manifest.contains("snapshot")) {
        const auto& snap = manifest.at("snapshot");
        if (snap.is_string() && !snap.get_ref<const string&>().empty()) {
            return {snap.get_ref<const string&>(), snap};
        }
        if (snap.is_object()) {
            for (const char* key : {"id", "snapshot_id"}) {
                if (snap.contains(key) && snap.at(key).is_string()) {
                    const auto& val = snap.at(key).get_ref<const string&>();
                    if (!val.empty()) {
                        return {val, snap};
                    }
                }
            }
        }
    }
    if (manifest.contains("id")) {
        const auto& id = manifest.at("id");
        if (id.is_string() && !id.get_ref<const string&>().empty()) {
            return {id.get_ref<const string&>(), id};
        }
    }
    fail("catalog_invalid_manifest", "manifest does not contain an existing snapshot identifier");
}

bool is_windows_reserved_name(std::string_view segment) {
    const std::size_t dot = segment.find('.');
    const std::string_view stem = (dot == std::string_view::npos) ? segment : segment.substr(0, dot);
    string upper;
    upper.reserve(stem.size());
    for (char ch : stem) {
        upper.push_back(ascii_upper(ch));
    }
    if (upper == "CON" || upper == "PRN" || upper == "AUX" || upper == "NUL") {
        return true;
    }
    if (upper.size() == 4 && (upper.rfind("COM", 0) == 0 || upper.rfind("LPT", 0) == 0)) {
        return upper[3] >= '1' && upper[3] <= '9';
    }
    return false;
}

Path validate_safe_relative_ref(const string& raw_ref, std::size_t max_depth) {
    if (raw_ref.empty()) {
        fail("catalog_unsafe_ref", "shard reference must not be empty");
    }
    for (unsigned char ch : raw_ref) {
        if (ch < 0x20 || ch == '<' || ch == '>' || ch == ':' || ch == '"' || ch == '|' || ch == '?' || ch == '*') {
            fail("catalog_unsafe_ref", "shard reference contains disallowed character: " + raw_ref);
        }
    }
    if (raw_ref.front() == '/' || raw_ref.front() == '\\') {
        fail("catalog_unsafe_ref", "shard reference must be relative: " + raw_ref);
    }

    std::vector<string> segments;
    std::size_t start = 0;
    while (start <= raw_ref.size()) {
        const std::size_t slash = raw_ref.find('/', start);
        const std::size_t bslash = raw_ref.find('\\', start);
        const std::size_t sep = std::min(slash, bslash);
        const string seg = (sep == string::npos) ? raw_ref.substr(start) : raw_ref.substr(start, sep - start);
        if (seg.empty() || seg == "." || seg == "..") {
            fail("catalog_unsafe_ref", "shard reference contains invalid path segment: " + raw_ref);
        }
        if (is_windows_reserved_name(seg)) {
            fail("catalog_unsafe_ref", "shard reference uses reserved device name: " + raw_ref);
        }
        segments.push_back(seg);
        if (segments.size() > max_depth) {
            fail("catalog_bounds_exceeded", "shard reference exceeds max_depth: " + raw_ref);
        }
        if (sep == string::npos) {
            break;
        }
        start = sep + 1;
    }

    if (segments.size() == 1 && ascii_iequals(segments.front(), "manifest.json")) {
        fail("catalog_unsafe_ref", "shard reference cannot overwrite manifest.json");
    }

    Path rel;
    for (const auto& seg : segments) {
        rel /= path(seg);
    }
    return rel;
}

string extract_shard_ref_string(const Json& entry) {
    if (entry.is_string()) {
        return entry.get_ref<const string&>();
    }
    if (entry.is_object()) {
        for (const char* key : {"path", "ref", "file", "relative_path", "location", "href"}) {
            if (entry.contains(key)) {
                const auto& val = entry.at(key);
                if (!val.is_string()) {
                    fail("catalog_invalid_manifest", string("shard entry field '") + key + "' must be a string");
                }
                return val.get_ref<const string&>();
            }
        }
        fail("catalog_invalid_manifest", "shard entry object is missing a relative path reference");
    }
    fail("catalog_invalid_manifest", "shard entry must be a string or object");
}

std::vector<Path> collect_shard_refs(const Json& manifest, std::size_t max_depth) {
    const Json* container = nullptr;
    if (manifest.contains("shards")) {
        container = &manifest.at("shards");
    } else {
        for (const char* fallback_key : {"chunks", "parts", "files"}) {
            if (manifest.contains(fallback_key)) {
                container = &manifest.at(fallback_key);
                break;
            }
        }
    }
    if (container == nullptr) {
        return {};
    }
    if (!container->is_array() && !container->is_object()) {
        fail("catalog_invalid_manifest", "manifest shard collection must be an array or object");
    }

    std::vector<Path> ordered;
    std::set<string> seen;
    auto add_entry = [&](const Json& entry) {
        const string raw_ref = extract_shard_ref_string(entry);
        const Path rel = validate_safe_relative_ref(raw_ref, max_depth);
        const string norm_key = rel.generic_string();
        if (seen.insert(norm_key).second) {
            ordered.push_back(rel);
        }
    };

    if (container->is_array()) {
        for (const auto& entry : *container) {
            add_entry(entry);
        }
    } else {
        for (const auto& item : container->items()) {
            add_entry(item.value());
        }
    }
    return ordered;
}

std::size_t verify_source_regular_file(const Path& root, const Path& rel, std::size_t max_bytes, const string& missing_code) {
    Path cur = root;
    const std::vector<Path> parts = split_components(rel);
    if (parts.empty()) {
        fail("catalog_unsafe_ref", "empty relative file path");
    }
    for (std::size_t i = 0; i + 1 < parts.size(); ++i) {
        cur /= parts[i];
        std::error_code ec;
        const fs::file_status st = fs::symlink_status(cur, ec);
        if (ec == std::errc::no_such_file_or_directory) {
            fail(missing_code, "referenced parent directory missing: " + u8(cur));
        }
        if (ec) {
            fail("catalog_io_error", "failed inspecting parent directory: " + u8(cur));
        }
        ensure_not_symlink_or_reparse(st, cur, true, "catalog_invalid_source");
    }

    cur /= parts.back();
    std::error_code ec;
    const fs::file_status st = fs::symlink_status(cur, ec);
    if (ec == std::errc::no_such_file_or_directory) {
        fail(missing_code, "referenced file does not exist: " + u8(cur));
    }
    if (ec) {
        fail("catalog_io_error", "failed inspecting source file: " + u8(cur));
    }
    ensure_not_symlink_or_reparse(st, cur, false, "catalog_invalid_source");

    const std::uintmax_t sz = fs::file_size(cur, ec);
    if (ec) {
        fail("catalog_io_error", "failed reading file size: " + u8(cur));
    }
    if (sz > static_cast<std::uintmax_t>(max_bytes)) {
        fail("catalog_bounds_exceeded", "file exceeds byte limit: " + u8(cur));
    }
    return static_cast<std::size_t>(sz);
}

void copy_file_byte_for_byte(const Path& src, const Path& dst, std::size_t expected_bytes, std::size_t max_bytes) {
    std::error_code ec;
    const fs::file_status st = fs::symlink_status(src, ec);
    if (ec) {
        fail("catalog_io_error", "failed re-inspecting source file: " + u8(src));
    }
    ensure_not_symlink_or_reparse(st, src, false, "catalog_invalid_source");

    std::ifstream in(src, std::ios::binary);
    if (!in.is_open()) {
        fail("catalog_io_error", "failed opening source file for reading: " + u8(src));
    }
    std::ofstream out(dst, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        fail("catalog_io_error", "failed opening staged file for writing: " + u8(dst));
    }

    std::vector<char> buffer(65536);
    std::size_t copied = 0;
    while (in) {
        in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const std::streamsize got = in.gcount();
        if (got > 0) {
            const auto chunk = static_cast<std::size_t>(got);
            if (chunk > max_bytes - copied) {
                fail("catalog_bounds_exceeded", "file grew beyond byte bound during copy: " + u8(src));
            }
            out.write(buffer.data(), got);
            if (!out) {
                fail("catalog_io_error", "failed writing staged file: " + u8(dst));
            }
            copied += chunk;
        }
        if (in.bad()) {
            fail("catalog_io_error", "failed reading source file: " + u8(src));
        }
    }

    out.flush();
    if (!out) {
        fail("catalog_io_error", "failed flushing staged file: " + u8(dst));
    }
    out.close();
    if (!out) {
        fail("catalog_io_error", "failed closing staged file: " + u8(dst));
    }
    if (copied != expected_bytes) {
        fail("catalog_io_error", "source file size changed during copy: " + u8(src));
    }
}

string make_unique_suffix(std::size_t attempt) {
    const auto ticks = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::to_string(ticks) + "-" + std::to_string(attempt);
}

Path create_unique_staging_dir(const Path& parent, const Path& dest_name) {
    const string base = u8(dest_name);
    for (std::size_t attempt = 0; attempt < 64; ++attempt) {
        const Path candidate = parent / path("." + base + ".cx-stage-" + make_unique_suffix(attempt));
        std::error_code ec;
        if (fs::create_directory(candidate, ec)) {
            return candidate;
        }
        if (ec && ec != std::errc::file_exists) {
            fail("catalog_io_error", "failed creating staging directory: " + u8(candidate));
        }
    }
    fail("catalog_publish_failed", "unable to allocate unique staging directory");
}

Path reserve_unique_backup_path(const Path& parent, const Path& dest_name) {
    const string base = u8(dest_name);
    for (std::size_t attempt = 0; attempt < 64; ++attempt) {
        const Path candidate = parent / path("." + base + ".cx-backup-" + make_unique_suffix(attempt));
        std::error_code ec;
        fs::symlink_status(candidate, ec);
        if (ec == std::errc::no_such_file_or_directory) {
            return candidate;
        }
        if (ec) {
            fail("catalog_io_error", "failed probing backup path: " + u8(candidate));
        }
    }
    fail("catalog_publish_failed", "unable to allocate unique backup path");
}

void ensure_staging_subdirectories(const Path& staging_root, const Path& rel_file) {
    const Path parent = rel_file.parent_path();
    if (parent.empty()) {
        return;
    }
    Path cur = staging_root;
    for (const auto& seg : split_components(parent)) {
        cur /= seg;
        std::error_code ec;
        const fs::file_status st = fs::symlink_status(cur, ec);
        if (ec == std::errc::no_such_file_or_directory) {
            if (!fs::create_directory(cur, ec) && ec) {
                fail("catalog_io_error", "failed creating staged directory: " + u8(cur));
            }
        } else if (ec) {
            fail("catalog_io_error", "failed inspecting staged directory: " + u8(cur));
        } else {
            ensure_not_symlink_or_reparse(st, cur, true, "catalog_io_error");
        }
    }
}

} // namespace

Json publish_catalog(const Catalog& catalog, const Path& destination, const StoreOptions& options) {
    const Bounds& bounds = options.bounds;
    if (bounds.max_manifest_bytes == 0 || bounds.max_total_bytes == 0 || bounds.max_depth == 0) {
        fail("catalog_bounds_exceeded", "catalog publication bounds must be non-zero");
    }
    if (!catalog.manifest.is_object()) {
        fail("catalog_invalid_manifest", "catalog manifest must be a JSON object");
    }
    check_json_depth(catalog.manifest, bounds.max_depth);

    if (catalog.records.is_array() && catalog.records.size() > bounds.max_records) {
        fail("catalog_bounds_exceeded", "catalog records exceed max_records");
    }

    const ValidatedPath src = resolve_safe_dir(catalog.root, true, "catalog_invalid_source");
    const ValidatedPath dst = resolve_safe_dir(destination, false, "catalog_invalid_destination");
    if (!dst.canonical.has_parent_path() || dst.canonical == dst.canonical.root_path() ||
        dst.canonical.filename().empty() || dst.canonical.filename() == "." || dst.canonical.filename() == "..") {
        fail("catalog_invalid_destination", "destination must name a publishable directory");
    }
    verify_relative_containment(src, dst, "catalog_invalid_destination");

    const auto [snapshot_id, snapshot_value] = extract_existing_snapshot(catalog.manifest);
    const std::vector<Path> shard_refs = collect_shard_refs(catalog.manifest, bounds.max_depth);

    const Path manifest_rel = path("manifest.json");
    const std::size_t manifest_bytes =
        verify_source_regular_file(src.canonical, manifest_rel, bounds.max_manifest_bytes, "catalog_missing_file");
    if (manifest_bytes == 0) {
        fail("catalog_invalid_manifest", "manifest.json must not be empty");
    }
    if (manifest_bytes > bounds.max_total_bytes) {
        fail("catalog_bounds_exceeded", "manifest.json exceeds max_total_bytes");
    }

    std::size_t total_bytes = manifest_bytes;
    std::vector<std::size_t> shard_sizes;
    shard_sizes.reserve(shard_refs.size());
    for (const auto& rel : shard_refs) {
        const std::size_t sz =
            verify_source_regular_file(src.canonical, rel, bounds.max_shard_bytes, "catalog_missing_file");
        if (sz > bounds.max_total_bytes - total_bytes) {
            fail("catalog_bounds_exceeded", "catalog total staged bytes exceed max_total_bytes");
        }
        total_bytes += sz;
        shard_sizes.push_back(sz);
    }

    const Path dest_path = dst.canonical;
    const Path dest_parent = dest_path.parent_path();

    std::error_code pre_ec;
    const fs::file_status pre_st = fs::symlink_status(dest_path, pre_ec);
    if (pre_ec && pre_ec != std::errc::no_such_file_or_directory) {
        fail("catalog_io_error", "failed inspecting destination: " + u8(dest_path));
    }
    if (!pre_ec) {
        ensure_not_symlink_or_reparse(pre_st, dest_path, true, "catalog_invalid_destination");
        if (!options.replace) {
            fail("catalog_destination_exists", "destination already exists and replace is false: " + u8(dest_path));
        }
    }

    if (!fs::exists(dest_parent, pre_ec)) {
        if (pre_ec) {
            fail("catalog_io_error", "failed inspecting destination parent: " + u8(dest_parent));
        }
        if (!fs::create_directories(dest_parent, pre_ec) && pre_ec) {
            fail("catalog_io_error", "failed creating destination parent directories: " + u8(dest_parent));
        }
    } else if (pre_ec) {
        fail("catalog_io_error", "failed checking destination parent: " + u8(dest_parent));
    }

    const ValidatedPath verified_parent = resolve_safe_dir(dest_parent, true, "catalog_invalid_destination");
    const Path final_dest = verified_parent.canonical / dest_path.filename();

    TempDirGuard stage_guard;
    stage_guard.dir = create_unique_staging_dir(verified_parent.canonical, dest_path.filename());
    stage_guard.active = true;

    copy_file_byte_for_byte(src.canonical / manifest_rel, stage_guard.dir / manifest_rel, manifest_bytes, bounds.max_manifest_bytes);
    for (std::size_t i = 0; i < shard_refs.size(); ++i) {
        ensure_staging_subdirectories(stage_guard.dir, shard_refs[i]);
        copy_file_byte_for_byte(src.canonical / shard_refs[i], stage_guard.dir / shard_refs[i], shard_sizes[i], bounds.max_shard_bytes);
    }

    bool replaced = false;
    std::error_code commit_ec;
    const fs::file_status target_st = fs::symlink_status(final_dest, commit_ec);
    if (commit_ec == std::errc::no_such_file_or_directory) {
        commit_ec.clear();
        fs::rename(stage_guard.dir, final_dest, commit_ec);
        if (commit_ec) {
            fail("catalog_publish_failed", "failed committing staged catalog to destination: " + u8(final_dest));
        }
        stage_guard.active = false;
    } else if (commit_ec) {
        fail("catalog_io_error", "failed inspecting destination before commit: " + u8(final_dest));
    } else {
        ensure_not_symlink_or_reparse(target_st, final_dest, true, "catalog_invalid_destination");
        if (!options.replace) {
            fail("catalog_destination_exists", "destination already exists and replace is false: " + u8(final_dest));
        }

        const Path backup = reserve_unique_backup_path(verified_parent.canonical, dest_path.filename());
        fs::rename(final_dest, backup, commit_ec);
        if (commit_ec) {
            fail("catalog_publish_failed", "failed moving existing destination to backup before commit: " + u8(final_dest));
        }

        fs::rename(stage_guard.dir, final_dest, commit_ec);
        if (commit_ec) {
            std::error_code rollback_ec;
            fs::rename(backup, final_dest, rollback_ec);
            if (rollback_ec) {
                fail("catalog_publish_failed",
                     "failed committing staged catalog and failed restoring backup at: " + u8(final_dest));
            }
            fail("catalog_publish_failed", "failed committing staged catalog; restored previous snapshot at: " + u8(final_dest));
        }

        stage_guard.active = false;
        replaced = true;
        std::error_code cleanup_ec;
        fs::remove_all(backup, cleanup_ec);
    }

    Json coverage_value = catalog.coverage;
    if ((!coverage_value.is_object() || coverage_value.empty()) && catalog.manifest.contains("coverage") &&
        catalog.manifest.at("coverage").is_object()) {
        coverage_value = catalog.manifest.at("coverage");
    }
    if (!coverage_value.is_object()) {
        coverage_value = Json::object();
    }

    Json result = Json::object();
    result["path"] = u8(final_dest);
    result["source"] = u8(src.canonical);
    result["snapshot"] = snapshot_value;
    result["snapshot_id"] = snapshot_id;
    result["coverage"] = coverage_value;
    result["replaced"] = replaced;
    result["shard_count"] = shard_refs.size();
    result["total_bytes"] = total_bytes;
    return result;
}

} // namespace cx::upstream_native
