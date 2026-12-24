// SPDX-License-Identifier: Apache-2.0
#include "native_catalog.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <limits>
#include <set>
#include <string_view>
#include <system_error>

namespace cx::upstream_native {
namespace {

[[noreturn]] void store_error(const char *code, const std::string &message) {
    cx::fail(code, message);
}

bool safe_label(std::string_view value) {
    if (value.empty() || value == "." || value == "..") return false;
    for (unsigned char c : value) {
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.')) return false;
    }
    return true;
}

bool has_symlink_component(const Path &input) {
    std::error_code ec;
    Path p = input;
    Path current;
    for (const auto &part : p) {
        current /= part;
        auto st = std::filesystem::symlink_status(current, ec);
        if (ec) {
            ec.clear();
            continue;
        }
        if (std::filesystem::is_symlink(st)) return true;
    }
    return false;
}

Path canonical_existing(const Path &p) {
    std::error_code ec;
    auto result = std::filesystem::weakly_canonical(p, ec);
    if (ec) store_error("store_path", "could not resolve store path");
    return result;
}

bool contains_path(const Path &parent, const Path &child) {
    auto a = parent.begin(), b = child.begin();
    for (; a != parent.end() && b != child.end(); ++a, ++b) {
        if (*a != *b) return false;
    }
    return a == parent.end();
}

std::string bounded_file(const Path &p, std::size_t limit) {
    std::error_code ec;
    auto st = std::filesystem::symlink_status(p, ec);
    if (ec || std::filesystem::is_symlink(st) || !std::filesystem::is_regular_file(st))
        store_error("store_input", "catalog contains a non-regular or unsafe file");
    auto size = std::filesystem::file_size(p, ec);
    if (ec || size > limit) store_error("store_bound", "catalog file exceeds configured bound");
    std::ifstream in(p, std::ios::binary);
    if (!in) store_error("store_input", "could not open catalog file");
    std::string out;
    out.reserve(static_cast<std::size_t>(size));
    std::array<char, 64 * 1024> chunk{};
    while (in) {
        in.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
        const auto n = in.gcount();
        if (n > 0) {
            if (out.size() > limit - static_cast<std::size_t>(n))
                store_error("store_bound", "catalog file exceeds configured bound");
            out.append(chunk.data(), static_cast<std::size_t>(n));
        }
    }
    if (!in.eof()) store_error("store_input", "could not read catalog file");
    return out;
}

void write_new_file(const Path &p, std::string_view data) {
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    if (!out) store_error("store_write", "could not create staged catalog file");
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    out.flush();
    if (!out) store_error("store_write", "could not write staged catalog file");
}

std::string label_for(const Catalog &catalog) {
    if (!catalog.manifest.is_object() || !catalog.manifest.contains("snapshotId") ||
        !catalog.manifest["snapshotId"].is_string())
        store_error("store_manifest", "catalog snapshotId is missing or invalid");
    auto label = catalog.manifest["snapshotId"].get<std::string>();
    if (!safe_label(label)) store_error("store_label", "catalog snapshotId is not a safe store label");
    return label;
}

Path index_path(const Path &store) { return store / "index.json"; }

Json read_index(const Path &store) {
    const auto p = index_path(store);
    std::error_code ec;
    auto st = std::filesystem::symlink_status(p, ec);
    if (ec || st.type() == std::filesystem::file_type::not_found) return Json::array();
    if (std::filesystem::is_symlink(st) || !std::filesystem::is_regular_file(st))
        store_error("store_index", "store index is not a regular file");
    try {
        auto j = Json::parse(bounded_file(p, 8u * 1024u * 1024u));
        if (!j.is_array()) store_error("store_index", "store index has an invalid format");
        return j;
    } catch (const cx::internal::Failure &) { throw; }
      catch (...) { store_error("store_index", "store index cannot be parsed"); }
}

void atomic_metadata(const Path &store, const Path &destination, std::string_view contents) {
    const Path temp = store / (".metadata-" + cx::nonce() + ".tmp");
    write_new_file(temp, contents);
    std::error_code ec;
    std::filesystem::rename(temp, destination, ec);
    if (ec) {
        std::filesystem::remove(temp, ec);
        store_error("store_publish", "could not atomically publish store metadata");
    }
}

} // namespace

Json import_catalog(const Path &source, const Path &store, const StoreOptions &options) {
    if (has_symlink_component(source) || has_symlink_component(store))
        store_error("store_path", "symlink or reparse-like path component is not accepted");
    Catalog catalog = load_catalog(source, options.bounds);
    const auto label = label_for(catalog);

    Path src = canonical_existing(source);
    Path dst = canonical_existing(store);
    if (contains_path(src, dst) || contains_path(dst, src))
        store_error("store_overlap", "source and store paths must not overlap");

    std::error_code ec;
    if (std::filesystem::exists(store, ec)) {
        if (ec || !std::filesystem::is_directory(store, ec) || has_symlink_component(store))
            store_error("store_path", "store must be a safe directory");
    } else {
        if (!std::filesystem::create_directories(store, ec) || ec)
            store_error("store_path", "could not create store directory");
    }
    const Path catalogs = store / "catalogs";
    if (!std::filesystem::exists(catalogs, ec)) {
        if (!std::filesystem::create_directory(catalogs, ec) || ec)
            store_error("store_path", "could not create catalog store directory");
    }
    if (has_symlink_component(catalogs) || !std::filesystem::is_directory(catalogs, ec))
        store_error("store_path", "catalog store directory is unsafe");

    const Path published = catalogs / label;
    if (std::filesystem::exists(published, ec)) {
        if (!options.replace)
            store_error("store_exists", "an immutable snapshot with this label already exists");
        store_error("store_replace_unsupported", "atomic replacement of an existing snapshot is unsupported");
    }

    const Path stage = catalogs / (".stage-" + cx::nonce());
    if (!std::filesystem::create_directory(stage, ec) || ec)
        store_error("store_stage", "could not create staging directory");
    bool stage_live = true;
    try {
        const auto manifest_bytes = bounded_file(source / "catalog.json", options.bounds.max_manifest_bytes);
        write_new_file(stage / "catalog.json", manifest_bytes);
        std::size_t total = manifest_bytes.size();
        if (!catalog.manifest.contains("shards") || !catalog.manifest["shards"].is_array())
            store_error("store_manifest", "catalog shard list is invalid");
        for (const auto &shard : catalog.manifest["shards"]) {
            if (!shard.is_object() || !shard.contains("path") || !shard["path"].is_string())
                store_error("store_manifest", "catalog shard path is invalid");
            const auto rel_text = shard["path"].get<std::string>();
            Path rel = cx::path(rel_text);
            if (rel.empty() || rel.is_absolute()) store_error("store_path", "catalog shard path is unsafe");
            for (const auto &part : rel) if (part == "..") store_error("store_path", "catalog shard path is unsafe");
            const auto input = source / rel;
            if (has_symlink_component(input)) store_error("store_path", "catalog shard traverses a symlink");
            const auto bytes = bounded_file(input, options.bounds.max_shard_bytes);
            if (bytes.size() > options.bounds.max_total_bytes - std::min(total, options.bounds.max_total_bytes))
                store_error("store_bound", "catalog exceeds configured total byte bound");
            total += bytes.size();
            const auto out = stage / rel;
            std::filesystem::create_directories(out.parent_path(), ec);
            if (ec || has_symlink_component(out.parent_path())) store_error("store_stage", "could not create safe shard directory");
            write_new_file(out, bytes);
        }

        Json record = Json::object();
        record["snapshotId"] = label;
        record["path"] = std::string("catalogs/") + label;
        record["sources"] = catalog.manifest.value("sources", Json::array());
        record["coverage"] = catalog.manifest.value("coverage", Json::object());
        record["integrityVerified"] = false;
        record["importedAt"] = std::chrono::system_clock::now().time_since_epoch().count();

        std::filesystem::rename(stage, published, ec);
        if (ec) store_error("store_publish", "could not publish staged catalog directory");
        stage_live = false;
        Json index = read_index(store);
        for (const auto &entry : index) {
            if (entry.is_object() && entry.value("snapshotId", std::string()) == label)
                store_error("store_exists", "store index already contains this snapshot label");
        }
        index.push_back(record);
        atomic_metadata(store, index_path(store), index.dump(2));
        atomic_metadata(store, store / "active.json", record.dump(2));
        return Json{{"ok", true}, {"snapshotId", label}, {"integrityVerified", false},
                    {"catalog", (published / "catalog.json").string()}, {"coverage", record["coverage"]}};
    } catch (...) {
        if (stage_live) {
            std::error_code ignored;
            std::filesystem::remove_all(stage, ignored);
        }
        throw;
    }
}

std::vector<Path> stored_catalogs(const Path &store, const Strings &selectors) {
    if (has_symlink_component(store)) store_error("store_path", "store path contains a symlink");
    const auto index = read_index(store);
    std::set<std::string> wanted(selectors.begin(), selectors.end());
    std::vector<Path> result;
    for (const auto &entry : index) {
        if (!entry.is_object() || !entry.contains("snapshotId") || !entry["snapshotId"].is_string() ||
            !entry.contains("path") || !entry["path"].is_string()) continue;
        const auto label = entry["snapshotId"].get<std::string>();
        if (!wanted.empty() && !wanted.contains(label)) continue;
        const Path rel = cx::path(entry["path"].get<std::string>());
        if (rel.is_absolute()) continue;
        bool unsafe = false;
        for (const auto &part : rel) if (part == "..") unsafe = true;
        if (unsafe) continue;
        const auto p = store / rel;
        if (has_symlink_component(p)) continue;
        std::error_code ec;
        if (std::filesystem::is_regular_file(p / "catalog.json", ec)) result.push_back(p);
    }
    return result;
}

Json inspect_store(const Path &store) {
    const auto index = read_index(store);
    Json items = Json::array();
    for (const auto &entry : index) {
        if (!entry.is_object()) continue;
        Json item = entry;
        item["available"] = false;
        if (entry.contains("path") && entry["path"].is_string()) {
            Path rel = cx::path(entry["path"].get<std::string>());
            bool safe = !rel.is_absolute();
            for (const auto &part : rel) if (part == "..") safe = false;
            if (safe && !has_symlink_component(store / rel)) {
                std::error_code ec;
                item["available"] = std::filesystem::is_regular_file(store / rel / "catalog.json", ec);
            }
        }
        items.push_back(std::move(item));
    }
    return Json{{"format", "cx-upstream-store/1"}, {"catalogs", std::move(items)},
                {"integrityVerified", false}};
}

} // namespace cx::upstream_native
