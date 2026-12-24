// SPDX-License-Identifier: Apache-2.0
#include "catalog_publication_sync.hpp"
#include "catalog_read_detail.hpp"
#include <algorithm>
#include <fstream>
#include <limits>
#include <set>
#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace cx::upstream_native {
namespace {
using namespace catalog_read_detail;

Path explicit_local(const Path& input) {
    const auto s = u8(input);
    if (s.empty() || s.find('\0') != string::npos || s.find("://") != string::npos ||
        s.starts_with("//") || s.starts_with("\\\\") ||
        (input.has_root_name() && !input.is_absolute()))
        catalog_error("catalog_sync_path", "an explicit ordinary local path is required");
    return fs::absolute(input).lexically_normal();
}

void ordinary_components(const Path& p) {
    auto current = p.root_path();
    for (const auto& part : p.relative_path()) {
        current /= part;
        std::error_code ec;
        const auto status = fs::symlink_status(current, ec);
        if (ec == std::errc::no_such_file_or_directory || status.type() == fs::file_type::not_found) break;
        if (ec || fs::is_symlink(status))
            catalog_error("catalog_sync_path", "linked or unreadable path components are not supported");
#ifdef _WIN32
        const auto attributes = GetFileAttributesW(current.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
            catalog_error("catalog_sync_path", "reparse points are not supported");
#endif
    }
}

string path_key(const Path& p) {
    auto s = u8(p.lexically_normal());
#ifdef _WIN32
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : static_cast<char>(c);
    });
#endif
    return s;
}
bool contains_path(const Path& parent, const Path& child) {
    const auto a = path_key(parent), b = path_key(child);
    if (a == b) return true;
    const auto prefix = a.ends_with('/') || a.ends_with('\\') ? a : a + string(1, static_cast<char>(Path::preferred_separator));
    return b.starts_with(prefix);
}

// The OS releases the lock on process exit, including after an interrupted copy.
class WriterLock {
#ifdef _WIN32
    HANDLE handle = INVALID_HANDLE_VALUE;
#else
    int handle = -1;
#endif
public:
    explicit WriterLock(const Path& file) {
        ordinary_components(file);
        if (fs::exists(file) && !fs::is_regular_file(file))
            catalog_error("catalog_sync_lock", "lock must be an ordinary file");
#ifdef _WIN32
        handle = CreateFileW(file.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE)
            catalog_error("catalog_sync_lock", "cannot acquire publication writer lock");
#else
        handle = ::open(file.c_str(), O_CREAT | O_RDWR | O_NOFOLLOW, 0600);
        if (handle < 0) catalog_error("catalog_sync_lock", "cannot open publication writer lock");
        if (::flock(handle, LOCK_EX | LOCK_NB) != 0) {
            ::close(handle); handle = -1;
            catalog_error("catalog_sync_lock", "publication writer lock is busy");
        }
#endif
    }
    WriterLock(const WriterLock&) = delete;
    WriterLock& operator=(const WriterLock&) = delete;
    ~WriterLock() {
#ifdef _WIN32
        if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
#else
        if (handle >= 0) ::close(handle);
#endif
    }
};

void write_file(const Path& p, const string& bytes) {
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    if (!out) catalog_error("catalog_sync_write", "cannot open staged file");
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    out.close();
    if (!out) catalog_error("catalog_sync_write", "cannot finish staged file");
}

void replace_index(const Path& root, const Json& index, const Bounds& bounds) {
    const auto bytes = index.dump(2) + "\n";
    if (bytes.size() > bounds.max_manifest_bytes)
        catalog_error("catalog_sync_bounds", "destination publication index exceeds its byte limit");
    const auto pending = root / "publication.sync-pending.json";
    const auto target = root / "publication.json";
    for (const auto& p : {pending, target}) {
        ordinary_components(p);
        if (fs::exists(p) && !fs::is_regular_file(p))
            catalog_error("catalog_sync_path", "publication index must be an ordinary file");
    }
    write_file(pending, bytes);
#ifdef _WIN32
    if (!MoveFileExW(pending.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        catalog_error("catalog_sync_commit", "cannot replace destination publication index");
#else
    std::error_code ec;
    fs::rename(pending, target, ec);
    if (ec) catalog_error("catalog_sync_commit", "cannot replace destination publication index");
#endif
}

struct MetadataFile {
    string name;
    Path source;
    std::size_t bytes;
    std::size_t limit;
};
struct Inventory {
    std::vector<MetadataFile> files;
    std::size_t bytes = 0;
    std::size_t shards = 0;
};
Inventory inventory(const Path& version, const string& id, const Bounds& bounds) {
    Inventory result;
    std::set<string> names;
    const auto add = [&](const Json& name, std::size_t limit) {
        const auto relative = relative_path(name, "publication metadata");
        const auto key = path_key(relative);
        if (!names.insert(key).second)
            catalog_error("catalog_sync_schema", "duplicate metadata path");
        const auto file = checked_file(version, name, "publication metadata");
        ordinary_components(file);
        const auto size = fs::file_size(file);
        if (size > limit || size > bounds.max_total_bytes - result.bytes)
            catalog_error("catalog_sync_bounds", "publication metadata exceeds its byte limits");
        const auto n = static_cast<std::size_t>(size);
        result.files.push_back({u8(relative), file, n, limit});
        result.bytes += n;
    };
    add(Json("catalog.json"), bounds.max_manifest_bytes);
    const auto manifest = parse_json(read_bounded(result.files.front().source, bounds.max_manifest_bytes, "catalog manifest"),
                                     "catalog manifest", bounds.max_depth);
    if (!observation_catalog(manifest) || manifest.value("snapshotId", string{}) != id ||
        !manifest.contains("shards") || !manifest.at("shards").is_array())
        catalog_error("catalog_sync_schema", "selected catalog must be an observation snapshot with declared shards");
    if (manifest.at("shards").size() > bounds.max_records)
        catalog_error("catalog_sync_bounds", "too many declared shards");
    for (const auto& shard : manifest.at("shards")) {
        require_string(shard, "path");
        add(shard.at("path"), bounds.max_shard_bytes);
        ++result.shards;
    }
    return result;
}

// A fresh staging directory is used for each attempt. Interrupted stages are
// never selected by the publication index.
class Stage {
    Path dir;
public:
    explicit Stage(const Path& root) {
        for (unsigned i = 0; i < 10000; ++i) {
            auto candidate = root / (".catalog-sync-stage-" + std::to_string(i));
            std::error_code ec;
            if (fs::create_directory(candidate, ec)) { dir = candidate; return; }
            if (ec && ec != std::errc::file_exists)
                catalog_error("catalog_sync_stage", "cannot create staging directory");
        }
        catalog_error("catalog_sync_stage", "no staging directory is available");
    }
    const Path& path() const { return dir; }
    Stage(const Stage&) = delete;
    Stage& operator=(const Stage&) = delete;
    ~Stage() {
        if (!dir.empty()) { std::error_code ec; fs::remove_all(dir, ec); }
    }
};
}

Json sync_catalog_publication(const Path& source, const Path& destination,
                              const string& snapshot, const Bounds& bounds) {
    const auto src = explicit_local(source), dst = explicit_local(destination);
    ordinary_components(src);
    ordinary_components(dst);
    const auto selected = select_catalog_publication(src, snapshot, bounds);
    if (selected.publication.is_null())
        catalog_error("catalog_sync_source", "source must be a local publication");
    const auto source_root = explicit_local(path(selected.publication.at("root").get<string>()));
    if (contains_path(source_root, dst) || contains_path(dst, source_root))
        catalog_error("catalog_sync_overlap", "source and destination publications must be separate");
    const auto id = selected.publication.at("snapshotId").get<string>();
    const auto relative = relative_path(selected.publication.at("path"), "snapshot path");
    const auto files = inventory(selected.path, id, bounds);
    // The catalog reader enforces the configured record and expansion limits.
    // Require observation-shaped records before copying any declared shard.
    const auto catalog = load_catalog(selected.path, bounds);
    for (const auto& record : catalog.records) observation_record_shape(record);

    if (fs::exists(dst) && !fs::is_directory(dst))
        catalog_error("catalog_sync_destination", "destination must be a local directory");
    fs::create_directories(dst);
    WriterLock lock(dst / "publication.lock");
    Json index{{"format", "cx-catalog-publication/1"}, {"activeSnapshot", id}, {"snapshots", Json::array()}};
    const auto index_file = dst / "publication.json";
    ordinary_components(index_file);
    if (fs::exists(index_file)) {
        // Selection validates the index and its active snapshot.
        const auto active = select_catalog_publication(dst, {}, bounds);
        if (active.publication.is_null())
            catalog_error("catalog_sync_destination", "invalid destination publication");
        index = parse_json(read_bounded(index_file, bounds.max_manifest_bytes, "publication index"),
                           "publication index", bounds.max_depth);
    } else {
        for (const auto& entry : fs::directory_iterator(dst))
            if (entry.path().filename() != Path("publication.lock"))
                catalog_error("catalog_sync_destination", "new destination must be empty");
    }
    bool resumed = false;
    for (const auto& entry : index.at("snapshots")) {
        if (entry.at("id") == id) {
            const auto existing = select_catalog_publication(dst, id, bounds);
            const auto installed = inventory(existing.path, id, bounds);
            if (installed.files.size() != files.files.size())
                catalog_error("catalog_sync_conflict", "published snapshot has a different file inventory");
            for (std::size_t i = 0; i < files.files.size(); ++i)
                if (installed.files[i].name != files.files[i].name || installed.files[i].bytes != files.files[i].bytes)
                    catalog_error("catalog_sync_conflict", "published snapshot has a different file inventory");
            for (std::size_t i = 0; i < files.files.size(); ++i)
                if (read_bounded(installed.files[i].source, installed.files[i].limit, "installed publication metadata") !=
                    read_bounded(files.files[i].source, files.files[i].limit, "source publication metadata"))
                    catalog_error("catalog_sync_conflict", "published snapshot ID already owns different metadata bytes");
            resumed = true;
            break;
        }
    }
    if (!resumed) {
        if (index.at("snapshots").size() >= 4096)
            catalog_error("catalog_sync_bounds", "destination snapshot limit reached");
        const auto target = dst / relative;
        ordinary_components(target);
        if (fs::exists(target))
            catalog_error("catalog_sync_conflict", "unpublished snapshot directory already exists");
        index["snapshots"].push_back({{"id", id}, {"path", selected.publication.at("path")},
            {"recordCount", catalog.records.size()}, {"shardCount", files.shards}});
        index["activeSnapshot"] = id;
        if ((index.dump(2) + "\n").size() > bounds.max_manifest_bytes)
            catalog_error("catalog_sync_bounds", "destination publication index exceeds its byte limit");
        Stage stage(dst);
        // Write the catalog last. Only manifest-declared metadata is copied.
        const auto copy = [&](const MetadataFile& file) {
            const auto output = stage.path() / path(file.name);
            fs::create_directories(output.parent_path());
            const auto bytes = read_bounded(file.source, file.limit, "publication metadata");
            if (bytes.size() != file.bytes)
                catalog_error("catalog_sync_source", "source metadata changed during copy");
            write_file(output, bytes);
        };
        for (std::size_t i = 1; i < files.files.size(); ++i) copy(files.files[i]);
        copy(files.files.front());
        fs::create_directories(target.parent_path());
        fs::rename(stage.path(), target);
        // If index replacement fails, the complete but unindexed directory
        // remains available for inspection. The previous active ID is intact.
    } else {
        index["activeSnapshot"] = id;
    }
    replace_index(dst, index, bounds);
    return {{"format", "cx-catalog-publication-sync/1"}, {"ok", true}, {"destination", u8(dst)},
        {"activeSnapshot", id}, {"available", true}, {"resumed", resumed},
        {"totalBytes", files.bytes}, {"copiedBytes", resumed ? 0 : files.bytes},
        {"files", files.files.size()}, {"shards", files.shards}, {"coverage", catalog.coverage}, {"issues", catalog.issues}, {"consumptionAllowed", false}};
}
}
