// SPDX-License-Identifier: Apache-2.0
#include <cx/fs/operations.hpp>

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

using cx::Path;
using cx::fs::DirectoryEntry;
using cx::fs::FileKind;
using cx::fs::FsError;
using cx::fs::FsErrorCode;
using cx::fs::FsOperation;
using cx::fs::WalkOptions;

[[noreturn]] void fail(std::string_view message) {
    std::cerr << "core_fs_operations: " << message << '\n';
    std::exit(EXIT_FAILURE);
}

void require(bool condition, std::string_view message) {
    if (!condition)
        fail(message);
}

Path checked_path(const std::filesystem::path &native) {
    auto result = Path::native(native);
    if (!result)
        fail("test path was rejected by Path::native");
    return std::move(*result);
}

Path child(const Path &parent, std::string_view name) {
    auto leaf = Path::from_utf8(name);
    if (!leaf)
        fail("test leaf was rejected by Path::from_utf8");
    auto result = parent.join(*leaf);
    if (!result)
        fail("test leaf could not be joined to its parent");
    return std::move(*result);
}

class OwnedTree {
    std::filesystem::path root_;

  public:
    OwnedTree() {
        const auto base = std::filesystem::temp_directory_path();
        for (unsigned int attempt = 0; attempt < 128; ++attempt) {
            root_ = base / ("cx-fs-operations-test-" +
                            std::to_string(std::chrono::steady_clock::now()
                                               .time_since_epoch()
                                               .count()) +
                            "-" + std::to_string(attempt));
            std::error_code error;
            if (std::filesystem::create_directory(root_, error))
                return;
            if (error && error != std::errc::file_exists)
                fail("could not create the test-owned root directory");
        }
        fail("could not choose a unique test-owned root directory");
    }

    OwnedTree(const OwnedTree &) = delete;
    OwnedTree &operator=(const OwnedTree &) = delete;

    ~OwnedTree() {
        std::error_code ignored;
        std::filesystem::remove_all(root_, ignored);
    }

    Path path() const { return checked_path(root_); }
};

void require_error(const auto &result, FsErrorCode reason, FsOperation operation,
                   std::string_view code, std::string_view operation_name) {
    require(!result, "expected a filesystem operation to fail");
    const FsError &error = result.error();
    require(error.reason() == reason, "filesystem error reason did not match");
    require(error.operation_id() == operation, "filesystem error operation id did not match");
    require(error.domain() == "cx.fs", "filesystem error domain did not match");
    require(error.code() == code, "filesystem error code did not match");
    require(error.operation() == operation_name, "filesystem error operation name did not match");
}

void test_create_stat_and_exists(const Path &root) {
    const Path nested = child(child(root, "create"), "nested");
    auto created = cx::fs::mkdirs(nested);
    require(static_cast<bool>(created), "mkdirs should create missing directory components");

    auto existing = cx::fs::mkdirs(nested);
    require(static_cast<bool>(existing), "mkdirs should succeed for an existing directory");

    auto directory_metadata = cx::fs::stat(nested);
    require(static_cast<bool>(directory_metadata), "stat should report an existing directory");
    require(directory_metadata->kind == FileKind::directory, "stat should identify a directory");
    require(!directory_metadata->size, "directory metadata should not promise a size");

    const Path file = child(nested, "data.bin");
    {
        std::ofstream output(file.native(), std::ios::binary);
        require(static_cast<bool>(output), "test should create its regular file");
        output << "abc";
    }
    auto file_metadata = cx::fs::stat(file);
    require(static_cast<bool>(file_metadata), "stat should report an existing regular file");
    require(file_metadata->kind == FileKind::regular, "stat should identify a regular file");
    require(file_metadata->size && *file_metadata->size == 3,
            "regular-file metadata should report its byte size");

    auto file_exists = cx::fs::exists(file);
    require(file_exists && *file_exists, "exists should be true for a regular file");
    auto directory_exists = cx::fs::exists(nested);
    require(directory_exists && *directory_exists, "exists should be true for a directory");

    const Path blocker = child(root, "not-a-directory");
    {
        std::ofstream output(blocker.native(), std::ios::binary);
        require(static_cast<bool>(output), "test should create the mkdirs blocker file");
    }
    auto rejected = cx::fs::mkdirs(child(blocker, "child"));
    require_error(rejected, FsErrorCode::not_directory, FsOperation::mkdirs,
                  "cx.fs.not_directory", "fs::mkdirs");
}

void test_missing_and_mutations(const Path &root) {
    const Path absent = child(root, "missing");
    auto exists = cx::fs::exists(absent);
    require(exists && !*exists, "exists should return false for a missing path");
    require_error(cx::fs::stat(absent), FsErrorCode::not_found, FsOperation::stat,
                  "cx.fs.not_found", "fs::stat");
    require_error(cx::fs::remove_file(absent), FsErrorCode::not_found, FsOperation::remove_file,
                  "cx.fs.not_found", "fs::remove_file");
    require_error(cx::fs::remove_empty_dir(absent), FsErrorCode::not_found,
                  FsOperation::remove_empty_dir, "cx.fs.not_found", "fs::remove_empty_dir");
    require_error(cx::fs::rename(absent, child(root, "missing-target")), FsErrorCode::not_found,
                  FsOperation::rename, "cx.fs.not_found", "fs::rename");

    const Path source = child(root, "rename-source");
    const Path destination = child(root, "rename-destination");
    {
        std::ofstream output(source.native(), std::ios::binary);
        require(static_cast<bool>(output), "test should create rename source file");
        output << "payload";
    }
    auto renamed = cx::fs::rename(source, destination);
    require(static_cast<bool>(renamed), "rename should move a file to a missing destination");
    auto old_exists = cx::fs::exists(source);
    auto new_exists = cx::fs::exists(destination);
    require(old_exists && !*old_exists, "rename should leave the source name absent");
    require(new_exists && *new_exists, "rename should make the destination name exist");

    require_error(cx::fs::remove_file(child(root, "empty-dir")), FsErrorCode::not_found,
                  FsOperation::remove_file, "cx.fs.not_found", "fs::remove_file");
}

void test_listing_ownership_and_removal(const Path &root) {
    const Path listing_root = child(root, "listing");
    const Path empty_dir = child(listing_root, "empty");
    require(static_cast<bool>(cx::fs::mkdirs(empty_dir)), "listing directories should be created");
    const Path listed_file = child(listing_root, "listed.txt");
    {
        std::ofstream output(listed_file.native(), std::ios::binary);
        require(static_cast<bool>(output), "test should create listed file");
        output << "x";
    }

    auto opened = cx::fs::walk(listing_root);
    require(static_cast<bool>(opened), "walk should open a directory root");
    auto walker = std::move(*opened);
    std::vector<DirectoryEntry> entries;
    for (;;) {
        auto next = walker.next();
        require(static_cast<bool>(next), "non-recursive listing should finish without error");
        if (!*next)
            break;
        entries.push_back(std::move(**next));
    }
    require(entries.size() == 2, "walk should yield each immediate child exactly once");
    bool saw_directory = false;
    bool saw_file = false;
    for (const auto &entry : entries) {
        require(entry.depth == 1, "immediate listing entries should have depth one");
        require(entry.path.parent() == listing_root, "entry paths should own the listed parent path");
        if (entry.path == empty_dir) {
            saw_directory = entry.kind == FileKind::directory;
        } else if (entry.path == listed_file) {
            saw_file = entry.kind == FileKind::regular;
        }
    }
    require(saw_directory && saw_file, "walk entries should carry their path and file kind");

    require_error(cx::fs::remove_file(listing_root), FsErrorCode::is_directory,
                  FsOperation::remove_file, "cx.fs.is_directory", "fs::remove_file");
    require_error(cx::fs::remove_empty_dir(listing_root), FsErrorCode::directory_not_empty,
                  FsOperation::remove_empty_dir, "cx.fs.directory_not_empty",
                  "fs::remove_empty_dir");
    require_error(cx::fs::remove_empty_dir(listed_file), FsErrorCode::not_directory,
                  FsOperation::remove_empty_dir, "cx.fs.not_directory", "fs::remove_empty_dir");

    auto removed_file = cx::fs::remove_file(listed_file);
    require(static_cast<bool>(removed_file), "remove_file should remove a regular file");
    auto still_there = cx::fs::exists(listed_file);
    require(still_there && !*still_there, "removed file should no longer exist");
    auto removed_empty = cx::fs::remove_empty_dir(empty_dir);
    require(static_cast<bool>(removed_empty), "remove_empty_dir should remove an empty directory");
    auto removed_root = cx::fs::remove_empty_dir(listing_root);
    require(static_cast<bool>(removed_root), "directory should become removable after its children");
}

void test_bounded_recursive_walk(const Path &root) {
    const Path tree = child(root, "bounded-tree");
    const Path first = child(tree, "first");
    const Path second = child(first, "second");
    require(static_cast<bool>(cx::fs::mkdirs(second)), "bounded traversal tree should be created");
    {
        std::ofstream output(child(second, "leaf.txt").native(), std::ios::binary);
        require(static_cast<bool>(output), "test should create bounded traversal leaf");
        output << "leaf";
    }

    WalkOptions options;
    options.recursive = true;
    options.max_depth = 1;
    auto opened = cx::fs::walk(tree, options);
    require(static_cast<bool>(opened), "walk should open a recursive traversal root");
    auto walker = std::move(*opened);
    bool saw_depth_limit = false;
    for (;;) {
        auto next = walker.next();
        if (!next) {
            require(next.error().reason() == FsErrorCode::depth_limit,
                    "recursive traversal should stop at its configured depth bound");
            require(next.error().operation_id() == FsOperation::walk_next,
                    "depth-limit error should identify DirectoryWalker::next");
            require(next.error().code() == "cx.fs.depth_limit" &&
                        next.error().operation() == "DirectoryWalker::next",
                    "depth-limit error should expose structured identifiers");
            saw_depth_limit = true;
            break;
        }
        if (!*next)
            break;
    }
    require(saw_depth_limit, "non-empty descent beyond max_depth should produce a depth error");
    auto after_error = walker.next();
    require(after_error && !*after_error, "walker should report EOF after its traversal error");

    WalkOptions limited;
    limited.recursive = true;
    limited.max_entries = 1;
    auto limited_open = cx::fs::walk(tree, limited);
    require(static_cast<bool>(limited_open), "entry-limited walk should open successfully");
    auto limited_walker = std::move(*limited_open);
    auto first_entry = limited_walker.next();
    require(first_entry && *first_entry, "entry-limited walk should yield its first entry");
    auto limit_error = limited_walker.next();
    require(!limit_error && limit_error.error().reason() == FsErrorCode::entry_limit,
            "walk should enforce its maximum yielded-entry count");
    require(limit_error.error().operation_id() == FsOperation::walk_next,
            "entry-limit error should identify DirectoryWalker::next");
}

} // namespace

int main() {
    OwnedTree tree;
    const Path root = tree.path();
    test_create_stat_and_exists(root);
    test_missing_and_mutations(root);
    test_listing_ownership_and_removal(root);
    test_bounded_recursive_walk(root);
    return EXIT_SUCCESS;
}
