// SPDX-License-Identifier: Apache-2.0
#include <cx/fs/temporary.hpp>
#include <cx/fs/operations.hpp>

#include <filesystem>
#include <iostream>
#include <string_view>
#include <utility>

namespace {

using cx::fs::TemporaryDirectory;
using cx::fs::TemporaryErrorCode;
using cx::fs::TemporaryFile;
using cx::fs::TemporaryOperation;

bool check(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        return false;
    }
    return true;
}

cx::Path checked_path(std::string_view text) {
    auto path = cx::Path::from_utf8(text);
    if (!path) {
        std::cerr << "Could not construct test path\n";
        std::exit(2);
    }
    return std::move(*path);
}

bool is_missing(const cx::Path &path) {
    if (path.empty()) return false;
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(path.native(), ec);
    return status.type() == std::filesystem::file_type::not_found &&
           (!ec || ec == std::errc::no_such_file_or_directory);
}

int run(const cx::Path &parent) {
    bool ok = true;
    std::error_code ec;
    const auto parent_status = std::filesystem::symlink_status(parent.native(), ec);
    if (ec || parent_status.type() != std::filesystem::file_type::directory) {
        std::cerr << "Fixture parent must be an existing directory entry, not a link\n";
        return 2;
    }

    cx::Path moved_file_path;
    {
        auto created = TemporaryFile::create(parent, "unit-file");
        ok &= check(static_cast<bool>(created), "temporary file creation succeeds");
        if (created) {
            TemporaryFile moved(std::move(*created));
            moved_file_path = moved.path();
            ok &= check(!created->owns_file(), "moving transfers temporary file ownership");
            ok &= check(moved.owns_file() && std::filesystem::is_regular_file(moved.path().native()),
                        "owned temporary file exists as a regular file");
            auto collision = cx::fs::open_write(moved.path(), cx::fs::WriteMode::create_new);
            ok &= check(!collision, "exclusive creation does not reopen an existing file");
        }
        ok &= check(is_missing(moved_file_path), "moved-to file owner removes file on destruction");
    }

    cx::Path kept_file_path;
    {
        auto created = TemporaryFile::create(parent, "kept-file");
        ok &= check(static_cast<bool>(created), "file for keep succeeds");
        if (created) {
            kept_file_path = created->keep();
            ok &= check(!created->owns_file(), "keep disables file path cleanup");
        }
    }
    ok &= check(std::filesystem::is_regular_file(kept_file_path.native()),
                "kept file remains after owner destruction");
    if (!is_missing(kept_file_path)) {
        auto removed = cx::fs::remove_file(kept_file_path);
        ok &= check(static_cast<bool>(removed), "test removes its kept file");
    }

    cx::Path released_file_path;
    {
        auto created = TemporaryFile::create(parent, "released-file");
        ok &= check(static_cast<bool>(created), "file for release succeeds");
        if (created) {
            released_file_path = created->release();
            ok &= check(!created->owns_file(), "release disables file path cleanup");
        }
    }
    ok &= check(std::filesystem::is_regular_file(released_file_path.native()),
                "released file remains after owner destruction");
    if (!is_missing(released_file_path)) {
        auto removed = cx::fs::remove_file(released_file_path);
        ok &= check(static_cast<bool>(removed), "test removes its released file");
    }

    cx::Path moved_directory_path;
    {
        auto created = TemporaryDirectory::create(parent, "unit-dir");
        ok &= check(static_cast<bool>(created), "temporary directory creation succeeds");
        if (created) {
            TemporaryDirectory moved(std::move(*created));
            moved_directory_path = moved.path();
            ok &= check(!created->owns_directory(), "moving transfers directory ownership");
            ok &= check(moved.owns_directory() && std::filesystem::is_directory(moved.path().native()),
                        "owned temporary directory exists");
        }
        ok &= check(is_missing(moved_directory_path), "moved-to directory owner removes directory on destruction");
    }

    cx::Path kept_directory_path;
    {
        auto created = TemporaryDirectory::create(parent, "kept-dir");
        ok &= check(static_cast<bool>(created), "directory for keep succeeds");
        if (created) {
            kept_directory_path = created->keep();
            ok &= check(!created->owns_directory(), "keep disables directory cleanup");
        }
    }
    ok &= check(std::filesystem::is_directory(kept_directory_path.native()),
                "kept directory remains after owner destruction");
    if (!is_missing(kept_directory_path)) {
        auto removed = cx::fs::remove_empty_dir(kept_directory_path);
        ok &= check(static_cast<bool>(removed), "test removes its kept empty directory");
    }

    cx::Path released_directory_path;
    {
        auto created = TemporaryDirectory::create(parent, "released-dir");
        ok &= check(static_cast<bool>(created), "directory for release succeeds");
        if (created) {
            released_directory_path = created->release();
            ok &= check(!created->owns_directory(), "release disables directory cleanup");
        }
    }
    ok &= check(std::filesystem::is_directory(released_directory_path.native()),
                "released directory remains after owner destruction");
    if (!is_missing(released_directory_path)) {
        auto removed = cx::fs::remove_empty_dir(released_directory_path);
        ok &= check(static_cast<bool>(removed), "test removes its released empty directory");
    }

    {
        auto directory = TemporaryDirectory::create(parent, "retry-dir");
        ok &= check(static_cast<bool>(directory), "directory for explicit retry succeeds");
        if (directory) {
            const auto path = directory->path();
            auto child = TemporaryFile::create(path, "owned-child");
            ok &= check(static_cast<bool>(child), "owned child creation succeeds");
            if (child) {
                const auto rejected = directory->remove();
                ok &= check(!rejected &&
                            rejected.error().code_id() == TemporaryErrorCode::remove_failed &&
                            rejected.error().operation_id() == TemporaryOperation::cleanup_directory,
                            "nonempty directory removal fails explicitly");
                ok &= check(directory->owns_directory() && child->owns_file() &&
                            std::filesystem::is_regular_file(child->path().native()),
                            "failed removal preserves both owners and child");
                ok &= check(static_cast<bool>(child->close_and_remove()),
                            "explicit child cleanup succeeds");
                ok &= check(!child->owns_file() && static_cast<bool>(child->close_and_remove()),
                            "committed child cleanup is idempotent");
                ok &= check(static_cast<bool>(directory->remove()),
                            "empty directory removal retry succeeds");
                ok &= check(!directory->owns_directory() && is_missing(path),
                            "successful directory removal relinquishes ownership");
                ok &= check(static_cast<bool>(directory->remove()),
                            "committed directory cleanup is idempotent");
            }
        }
    }

    auto invalid_prefix = TemporaryFile::create(parent, "bad/name");
    ok &= check(!invalid_prefix && invalid_prefix.error().code_id() == TemporaryErrorCode::invalid_prefix &&
                    invalid_prefix.error().operation_id() == TemporaryOperation::create_file,
                "invalid file prefix yields typed create error");
    auto invalid_directory_prefix = TemporaryDirectory::create(parent, "bad\\name");
    ok &= check(!invalid_directory_prefix &&
                    invalid_directory_prefix.error().code_id() == TemporaryErrorCode::invalid_prefix &&
                    invalid_directory_prefix.error().operation_id() == TemporaryOperation::create_directory,
                "invalid directory prefix yields typed create error");

    const cx::Path empty_parent;
    auto no_parent = TemporaryFile::create(empty_parent);
    ok &= check(!no_parent && no_parent.error().code_id() == TemporaryErrorCode::invalid_parent,
                "empty parent yields invalid_parent typed error");

    // A regular file made by this test is a safe, existing non-directory parent.
    cx::Path parent_file_path;
    {
        auto own_file = TemporaryFile::create(parent, "parent-file");
        ok &= check(static_cast<bool>(own_file), "test creates non-directory parent fixture");
        if (own_file) {
            parent_file_path = own_file->keep();
        }
    }
    auto wrong_parent = TemporaryDirectory::create(parent_file_path);
    ok &= check(!wrong_parent &&
                    wrong_parent.error().code_id() == TemporaryErrorCode::parent_not_directory &&
                    wrong_parent.error().operation_id() == TemporaryOperation::create_directory,
                "existing non-directory parent yields typed error");
    if (!is_missing(parent_file_path)) {
        auto removed = cx::fs::remove_file(parent_file_path);
        ok &= check(static_cast<bool>(removed), "test removes its parent fixture file");
    }

    return ok ? 0 : 1;
}

} // namespace

int main(int argc, char **argv) {
    if (argc != 2) {
        std::cerr << "Usage: core_fs_temporary <existing-test-parent>\n";
        return 2;
    }
    auto parent = cx::Path::from_utf8(argv[1]);
    if (!parent) {
        std::cerr << "Invalid UTF-8 fixture parent\n";
        return 2;
    }
    return run(*parent);
}
