#pragma once
// SPDX-License-Identifier: Apache-2.0
// Synchronous native-path metadata and directory operations.
#ifndef CX_FS_BUILDING_MODULE
#include <cx/core/path.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>
#endif

namespace cx::fs {

enum class FsErrorCode : std::uint8_t {
    native_error,
    not_found,
    status_unknown,
    invalid_option,
    invalid_path,
    is_directory,
    not_directory,
    is_symlink,
    directory_not_empty,
    depth_limit,
    entry_limit,
};

enum class FsOperation : std::uint8_t {
    none,
    stat,
    exists,
    mkdirs,
    rename,
    remove_file,
    remove_empty_dir,
    walk,
    walk_next,
};

// Path-free error record for filesystem operations. Native failures preserve
// their std::error_code; library-level rejections carry only a stable reason.
class FsError {
    FsErrorCode reason_;
    FsOperation operation_;
    std::error_code native_error_;

  public:
    FsError() = delete;

    explicit FsError(FsErrorCode reason, FsOperation operation,
                     std::error_code native_error = {}) noexcept
        : reason_(reason), operation_(operation), native_error_(native_error) {}

    [[nodiscard]] constexpr FsErrorCode reason() const noexcept { return reason_; }

    [[nodiscard]] constexpr FsOperation operation_id() const noexcept { return operation_; }

    [[nodiscard]] constexpr std::string_view domain() const noexcept { return "cx.fs"; }

    [[nodiscard]] constexpr std::string_view code() const noexcept {
        switch (reason_) {
        case FsErrorCode::native_error:
            return "cx.fs.native_error";
        case FsErrorCode::not_found:
            return "cx.fs.not_found";
        case FsErrorCode::status_unknown:
            return "cx.fs.status_unknown";
        case FsErrorCode::invalid_option:
            return "cx.fs.invalid_option";
        case FsErrorCode::invalid_path:
            return "cx.fs.invalid_path";
        case FsErrorCode::is_directory:
            return "cx.fs.is_directory";
        case FsErrorCode::not_directory:
            return "cx.fs.not_directory";
        case FsErrorCode::is_symlink:
            return "cx.fs.is_symlink";
        case FsErrorCode::directory_not_empty:
            return "cx.fs.directory_not_empty";
        case FsErrorCode::depth_limit:
            return "cx.fs.depth_limit";
        case FsErrorCode::entry_limit:
            return "cx.fs.entry_limit";
        }
        return "cx.fs.unknown";
    }

    [[nodiscard]] constexpr std::string_view operation() const noexcept {
        switch (operation_) {
        case FsOperation::none:
            return "";
        case FsOperation::stat:
            return "fs::stat";
        case FsOperation::exists:
            return "fs::exists";
        case FsOperation::mkdirs:
            return "fs::mkdirs";
        case FsOperation::rename:
            return "fs::rename";
        case FsOperation::remove_file:
            return "fs::remove_file";
        case FsOperation::remove_empty_dir:
            return "fs::remove_empty_dir";
        case FsOperation::walk:
            return "fs::walk";
        case FsOperation::walk_next:
            return "DirectoryWalker::next";
        }
        return "";
    }

    [[nodiscard]] const std::error_code &native_error() const noexcept {
        return native_error_;
    }

    [[nodiscard]] bool has_native_error() const noexcept {
        return static_cast<bool>(native_error_);
    }
};

enum class FileKind : std::uint8_t {
    regular,
    directory,
    symlink,
    block,
    character,
    fifo,
    socket,
    unknown,
};

enum class LinkPolicy : std::uint8_t {
    follow,
    no_follow,
};

struct Metadata {
    FileKind kind;
    std::optional<std::uintmax_t> size;
    std::filesystem::perms permissions;
};

namespace filesystem_operations_detail {

[[nodiscard]] inline FsError from_error_code(std::error_code error,
                                             FsOperation operation) noexcept {
    if (error == std::errc::no_such_file_or_directory)
        return FsError{FsErrorCode::not_found, operation, error};
    if (error == std::errc::is_a_directory)
        return FsError{FsErrorCode::is_directory, operation, error};
    if (error == std::errc::not_a_directory)
        return FsError{FsErrorCode::not_directory, operation, error};
    if (error == std::errc::directory_not_empty)
        return FsError{FsErrorCode::directory_not_empty, operation, error};
    return FsError{FsErrorCode::native_error, operation, error};
}

[[nodiscard]] constexpr FileKind file_kind(std::filesystem::file_type type) noexcept {
    switch (type) {
    case std::filesystem::file_type::regular:
        return FileKind::regular;
    case std::filesystem::file_type::directory:
        return FileKind::directory;
    case std::filesystem::file_type::symlink:
        return FileKind::symlink;
    case std::filesystem::file_type::block:
        return FileKind::block;
    case std::filesystem::file_type::character:
        return FileKind::character;
    case std::filesystem::file_type::fifo:
        return FileKind::fifo;
    case std::filesystem::file_type::socket:
        return FileKind::socket;
    case std::filesystem::file_type::none:
    case std::filesystem::file_type::not_found:
    case std::filesystem::file_type::unknown:
        return FileKind::unknown;
    }
    return FileKind::unknown;
}

[[nodiscard]] constexpr bool is_missing(std::filesystem::file_status status) noexcept {
    return status.type() == std::filesystem::file_type::not_found;
}

[[nodiscard]] constexpr bool is_uninitialized(std::filesystem::file_status status) noexcept {
    return status.type() == std::filesystem::file_type::none;
}

} // namespace filesystem_operations_detail

// Queries metadata. `no_follow` describes a symlink entry itself; `follow`
// describes its target. Size is present only for regular files. No timestamps
// or content identity are promised.
[[nodiscard]] inline Result<Metadata, FsError>
stat(const Path &path, LinkPolicy policy = LinkPolicy::follow) {
    std::error_code error;
    std::filesystem::file_status status;
    switch (policy) {
    case LinkPolicy::follow:
        status = std::filesystem::status(path.native(), error);
        break;
    case LinkPolicy::no_follow:
        status = std::filesystem::symlink_status(path.native(), error);
        break;
    default:
        return std::unexpected(FsError{FsErrorCode::invalid_option, FsOperation::stat});
    }
    if (error)
        return std::unexpected(
            filesystem_operations_detail::from_error_code(error, FsOperation::stat));
    if (filesystem_operations_detail::is_missing(status))
        return std::unexpected(FsError{FsErrorCode::not_found, FsOperation::stat});
    if (filesystem_operations_detail::is_uninitialized(status))
        return std::unexpected(FsError{FsErrorCode::status_unknown, FsOperation::stat});

    Metadata result{filesystem_operations_detail::file_kind(status.type()), std::nullopt,
                    status.permissions()};
    if (status.type() == std::filesystem::file_type::regular) {
        const std::uintmax_t size = std::filesystem::file_size(path.native(), error);
        if (error)
            return std::unexpected(
                filesystem_operations_detail::from_error_code(error, FsOperation::stat));
        result.size = size;
    }
    return result;
}

// Follows symlinks. A missing target, including a dangling symlink, returns
// false. Permission failures and other errors remain errors.
[[nodiscard]] inline Result<bool, FsError> exists(const Path &path) {
    std::error_code error;
    const std::filesystem::file_status status = std::filesystem::status(path.native(), error);
    if (error == std::errc::no_such_file_or_directory)
        return false;
    if (error)
        return std::unexpected(
            filesystem_operations_detail::from_error_code(error, FsOperation::exists));
    if (filesystem_operations_detail::is_missing(status))
        return false;
    if (filesystem_operations_detail::is_uninitialized(status))
        return std::unexpected(FsError{FsErrorCode::status_unknown, FsOperation::exists});
    return true;
}

// Creates missing directory components. Existing directories are success;
// an existing non-directory component is reported by the filesystem backend.
[[nodiscard]] inline Result<void, FsError> mkdirs(const Path &path) {
    std::error_code error;
    (void)std::filesystem::create_directories(path.native(), error);
    if (error)
        return std::unexpected(
            filesystem_operations_detail::from_error_code(error, FsOperation::mkdirs));
    return {};
}

// Uses std::filesystem::rename directly. Existing-target behavior follows the
// standard library and host filesystem; no cross-platform replacement promise
// is made.
[[nodiscard]] inline Result<void, FsError> rename(const Path &from, const Path &to) {
    std::error_code error;
    std::filesystem::rename(from.native(), to.native(), error);
    if (error)
        return std::unexpected(
            filesystem_operations_detail::from_error_code(error, FsOperation::rename));
    return {};
}

// Removes one non-directory entry, including a symlink entry. It never asks
// the filesystem to remove a directory recursively.
[[nodiscard]] inline Result<void, FsError> remove_file(const Path &path) {
    std::error_code error;
    const std::filesystem::file_status status = std::filesystem::symlink_status(path.native(), error);
    if (error)
        return std::unexpected(
            filesystem_operations_detail::from_error_code(error, FsOperation::remove_file));
    if (filesystem_operations_detail::is_missing(status))
        return std::unexpected(FsError{FsErrorCode::not_found, FsOperation::remove_file});
    if (filesystem_operations_detail::is_uninitialized(status))
        return std::unexpected(FsError{FsErrorCode::status_unknown, FsOperation::remove_file});
    if (status.type() == std::filesystem::file_type::directory)
        return std::unexpected(FsError{FsErrorCode::is_directory, FsOperation::remove_file});

    const bool removed = std::filesystem::remove(path.native(), error);
    if (error)
        return std::unexpected(
            filesystem_operations_detail::from_error_code(error, FsOperation::remove_file));
    if (!removed)
        return std::unexpected(FsError{FsErrorCode::not_found, FsOperation::remove_file});
    return {};
}

// Removes a directory only when empty. Symlink entries and non-directories are
// rejected before calling the non-recursive std::filesystem::remove operation.
[[nodiscard]] inline Result<void, FsError> remove_empty_dir(const Path &path) {
    std::error_code error;
    const std::filesystem::file_status status =
        std::filesystem::symlink_status(path.native(), error);
    if (error)
        return std::unexpected(
            filesystem_operations_detail::from_error_code(error, FsOperation::remove_empty_dir));
    if (filesystem_operations_detail::is_missing(status))
        return std::unexpected(FsError{FsErrorCode::not_found, FsOperation::remove_empty_dir});
    if (filesystem_operations_detail::is_uninitialized(status))
        return std::unexpected(
            FsError{FsErrorCode::status_unknown, FsOperation::remove_empty_dir});
    if (status.type() == std::filesystem::file_type::symlink)
        return std::unexpected(FsError{FsErrorCode::is_symlink, FsOperation::remove_empty_dir});
    if (status.type() != std::filesystem::file_type::directory)
        return std::unexpected(FsError{FsErrorCode::not_directory, FsOperation::remove_empty_dir});

    const bool removed = std::filesystem::remove(path.native(), error);
    if (error)
        return std::unexpected(filesystem_operations_detail::from_error_code(
            error, FsOperation::remove_empty_dir));
    if (!removed)
        return std::unexpected(FsError{FsErrorCode::not_found, FsOperation::remove_empty_dir});
    return {};
}

struct WalkOptions {
    bool recursive = false;
    std::size_t max_depth = 64;
    std::size_t max_entries = 100000;
};

struct DirectoryEntry {
    Path path;
    FileKind kind;
    // The root itself is not yielded. Immediate children have depth 1.
    std::size_t depth;
};

class DirectoryWalker;
namespace filesystem_operations_detail {
struct DirectoryWalkerFactory;
}

// Incremental, move-only traversal. Directory contents are not materialized or
// sorted. One traversal error is returned, after which next() reports EOF.
class DirectoryWalker {
    struct Frame {
        std::filesystem::directory_iterator current;
        std::filesystem::directory_iterator end;
        std::size_t depth;
        bool advance_pending = false;
        bool descend_pending = false;
        std::filesystem::path child_path;
    };

    WalkOptions options_;
    std::vector<Frame> stack_;
    std::size_t yielded_ = 0;
    bool finished_ = false;

    explicit DirectoryWalker(WalkOptions options, std::filesystem::directory_iterator first)
        : options_(options) {
        stack_.push_back(Frame{std::move(first), std::filesystem::directory_iterator{}, 1});
    }

    [[nodiscard]] Result<std::optional<DirectoryEntry>, FsError> terminal_error(FsError error) {
        finished_ = true;
        stack_.clear();
        return std::unexpected(std::move(error));
    }

    friend struct filesystem_operations_detail::DirectoryWalkerFactory;

  public:
    DirectoryWalker() = delete;
    DirectoryWalker(const DirectoryWalker &) = delete;
    DirectoryWalker &operator=(const DirectoryWalker &) = delete;

    DirectoryWalker(DirectoryWalker &&other) noexcept
        : options_(other.options_), stack_(std::move(other.stack_)), yielded_(other.yielded_),
          finished_(std::exchange(other.finished_, true)) {
        other.stack_.clear();
        other.yielded_ = 0;
    }

    DirectoryWalker &operator=(DirectoryWalker &&other) noexcept {
        if (this != &other) {
            options_ = other.options_;
            stack_ = std::move(other.stack_);
            yielded_ = other.yielded_;
            finished_ = std::exchange(other.finished_, true);
            other.stack_.clear();
            other.yielded_ = 0;
        }
        return *this;
    }

    ~DirectoryWalker() = default;

    [[nodiscard]] Result<std::optional<DirectoryEntry>, FsError> next() & {
        if (finished_)
            return std::optional<DirectoryEntry>{};

        while (!stack_.empty()) {
            Frame &frame = stack_.back();

            if (frame.descend_pending) {
                const std::filesystem::path child_path = frame.child_path;
                std::error_code error;
                std::filesystem::directory_iterator child(
                    child_path, std::filesystem::directory_options::none, error);
                if (error)
                    return terminal_error(filesystem_operations_detail::from_error_code(
                        error, FsOperation::walk_next));
                if (child != std::filesystem::directory_iterator{}) {
                    if (frame.depth >= options_.max_depth)
                        return terminal_error(
                            FsError{FsErrorCode::depth_limit, FsOperation::walk_next});
                    const std::size_t child_depth = frame.depth + 1;
                    stack_.push_back(Frame{std::move(child), std::filesystem::directory_iterator{},
                                           child_depth});
                    Frame &parent = stack_[stack_.size() - 2];
                    parent.child_path.clear();
                    parent.descend_pending = false;
                    parent.advance_pending = true;
                    continue;
                }
                frame.child_path.clear();
                frame.descend_pending = false;
                frame.advance_pending = true;
            }

            if (frame.advance_pending) {
                std::error_code error;
                frame.current.increment(error);
                frame.advance_pending = false;
                if (error)
                    return terminal_error(filesystem_operations_detail::from_error_code(
                        error, FsOperation::walk_next));
                continue;
            }

            if (frame.current == frame.end) {
                stack_.pop_back();
                continue;
            }

            if (frame.depth > options_.max_depth)
                return terminal_error(FsError{FsErrorCode::depth_limit, FsOperation::walk_next});

            std::error_code error;
            const std::filesystem::file_status status =
                std::filesystem::symlink_status(frame.current->path(), error);
            if (error)
                return terminal_error(filesystem_operations_detail::from_error_code(
                    error, FsOperation::walk_next));
            if (filesystem_operations_detail::is_missing(status))
                return terminal_error(FsError{FsErrorCode::not_found, FsOperation::walk_next});
            if (filesystem_operations_detail::is_uninitialized(status))
                return terminal_error(
                    FsError{FsErrorCode::status_unknown, FsOperation::walk_next});
            if (yielded_ >= options_.max_entries)
                return terminal_error(FsError{FsErrorCode::entry_limit, FsOperation::walk_next});

            auto owned_path = Path::native(frame.current->path());
            if (!owned_path)
                return terminal_error(FsError{FsErrorCode::invalid_path, FsOperation::walk_next});
            DirectoryEntry entry{std::move(*owned_path),
                                 filesystem_operations_detail::file_kind(status.type()), frame.depth};

            if (options_.recursive && status.type() == std::filesystem::file_type::directory) {
                frame.child_path = frame.current->path();
                frame.descend_pending = true;
            } else {
                frame.advance_pending = true;
            }
            ++yielded_;
            return std::optional<DirectoryEntry>{std::move(entry)};
        }

        finished_ = true;
        return std::optional<DirectoryEntry>{};
    }

    void next() && = delete;
};

namespace filesystem_operations_detail {

struct DirectoryWalkerFactory {
    [[nodiscard]] static DirectoryWalker make(WalkOptions options,
                                              std::filesystem::directory_iterator first) {
        return DirectoryWalker(options, std::move(first));
    }
};

} // namespace filesystem_operations_detail

// Opens the root directory without following a root symlink. Every discovered
// entry is classified with symlink_status; only actual directories are
// descended into. The traversal is live and may observe concurrent changes.
[[nodiscard]] inline Result<DirectoryWalker, FsError> walk(const Path &root,
                                                           WalkOptions options = {}) {
    std::error_code error;
    const std::filesystem::file_status root_status =
        std::filesystem::symlink_status(root.native(), error);
    if (error)
        return std::unexpected(
            filesystem_operations_detail::from_error_code(error, FsOperation::walk));
    if (filesystem_operations_detail::is_missing(root_status))
        return std::unexpected(FsError{FsErrorCode::not_found, FsOperation::walk});
    if (filesystem_operations_detail::is_uninitialized(root_status))
        return std::unexpected(FsError{FsErrorCode::status_unknown, FsOperation::walk});
    if (root_status.type() == std::filesystem::file_type::symlink)
        return std::unexpected(FsError{FsErrorCode::is_symlink, FsOperation::walk});
    if (root_status.type() != std::filesystem::file_type::directory)
        return std::unexpected(FsError{FsErrorCode::not_directory, FsOperation::walk});

    std::filesystem::directory_iterator first(
        root.native(), std::filesystem::directory_options::none, error);
    if (error)
        return std::unexpected(
            filesystem_operations_detail::from_error_code(error, FsOperation::walk));
    return filesystem_operations_detail::DirectoryWalkerFactory::make(options,
                                                                       std::move(first));
}

} // namespace cx::fs
