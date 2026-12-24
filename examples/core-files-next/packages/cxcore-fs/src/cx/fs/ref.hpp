#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_FS_BUILDING_MODULE
#include <cx/core/path.hpp>
#include <cx/core/read.hpp>
#include <cx/fs/file.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>
#endif

namespace cx::fs {

enum class ContentErrorCode : std::uint8_t {
    open_failed,
    read_failed,
    close_failed,
};

enum class ContentOperation : std::uint8_t {
    open_read,
    read_bytes,
    read_text,
    close,
};

// Fixed-size typed failure for whole-file content reads. The error retains the
// FileError or bounded io::ReadError metadata, but never stores a path or data.
class ContentError {
    ContentErrorCode kind_;
    ContentOperation operation_;
    std::optional<FileError> file_error_;
    std::optional<io::ReadError<FileError>> read_error_;
    std::optional<FileError> secondary_close_error_;

    constexpr ContentError(ContentErrorCode kind, ContentOperation operation,
                           std::optional<FileError> file_error,
                           std::optional<io::ReadError<FileError>> read_error,
                           std::optional<FileError> secondary_close_error) noexcept
        : kind_(kind), operation_(operation), file_error_(std::move(file_error)),
          read_error_(std::move(read_error)),
          secondary_close_error_(std::move(secondary_close_error)) {}

    [[nodiscard]] static constexpr ContentError open_failure(FileError error) noexcept {
        return ContentError(ContentErrorCode::open_failed, ContentOperation::open_read,
                            std::optional<FileError>{std::move(error)}, std::nullopt,
                            std::nullopt);
    }

    [[nodiscard]] static constexpr ContentError
    read_failure(ContentOperation operation, io::ReadError<FileError> error,
                 std::optional<FileError> secondary_close_error = std::nullopt) noexcept {
        return ContentError(ContentErrorCode::read_failed, operation, std::nullopt,
                            std::optional<io::ReadError<FileError>>{std::move(error)},
                            std::move(secondary_close_error));
    }

    [[nodiscard]] static constexpr ContentError close_failure(FileError error) noexcept {
        return ContentError(ContentErrorCode::close_failed, ContentOperation::close,
                            std::optional<FileError>{std::move(error)}, std::nullopt,
                            std::nullopt);
    }

    friend class FileRef;

  public:
    ContentError() = delete;

    [[nodiscard]] constexpr ContentErrorCode kind() const noexcept { return kind_; }

    [[nodiscard]] constexpr ContentOperation operation_id() const noexcept {
        return operation_;
    }

    [[nodiscard]] constexpr std::string_view domain() const noexcept { return "cx.fs"; }

    [[nodiscard]] constexpr std::string_view code() const noexcept {
        switch (kind_) {
        case ContentErrorCode::open_failed:
            return "cx.fs.content_open_failed";
        case ContentErrorCode::read_failed:
            return "cx.fs.content_read_failed";
        case ContentErrorCode::close_failed:
            return "cx.fs.content_close_failed";
        }
        return "cx.fs.content_unknown";
    }

    [[nodiscard]] constexpr std::string_view operation() const noexcept {
        switch (operation_) {
        case ContentOperation::open_read:
            return "FileRef::open_read";
        case ContentOperation::read_bytes:
            return "io::read_bytes";
        case ContentOperation::read_text:
            return "io::read_text";
        case ContentOperation::close:
            return "File::close";
        }
        return "";
    }

    // Present for an open failure or a primary close failure.
    [[nodiscard]] constexpr std::optional<FileError> file_error() const noexcept {
        return file_error_;
    }

    // Present for a bounded whole-stream read failure, including its consumed
    // count, endpoint cause, progressKnown flag, and optional UTF-8 byte offset.
    [[nodiscard]] constexpr std::optional<io::ReadError<FileError>>
    read_error() const noexcept {
        return read_error_;
    }

    // Present only when reading already failed and the explicit close also
    // failed. The read error remains primary in that case.
    [[nodiscard]] constexpr std::optional<FileError>
    secondary_close_error() const noexcept {
        return secondary_close_error_;
    }
};

// Owns a checked Path and performs no I/O until bytes() or text() is called.
class FileRef {
    Path path_;

  public:
    explicit FileRef(Path path) noexcept : path_(std::move(path)) {}

    [[nodiscard]] const Path &path() const & noexcept { return path_; }
    void path() && = delete;
    void path() const && = delete;

    // Opens a fresh File for each synchronous call. Both methods use a fixed
    // 16 KiB stack scratch span and explicitly close on every Result path;
    // allocation exceptions propagate and leave File's destructor as fallback.
    [[nodiscard]] Result<Buffer, ContentError>
    bytes(io::ReadOptions options = {}) const & {
        auto opened = open_read(path_);
        if (!opened)
            return std::unexpected(ContentError::open_failure(std::move(opened.error())));

        File endpoint = std::move(*opened);
        std::array<std::byte, 16u * 1024u> scratch_storage{};
        MutableBytes scratch{scratch_storage};
        auto content = io::read_bytes(endpoint, scratch, options);
        auto closed = endpoint.close();

        if (!content) {
            std::optional<FileError> secondary_close_error;
            if (!closed)
                secondary_close_error.emplace(std::move(closed.error()));
            return std::unexpected(ContentError::read_failure(
                ContentOperation::read_bytes, std::move(content.error()),
                std::move(secondary_close_error)));
        }
        if (!closed)
            return std::unexpected(ContentError::close_failure(std::move(closed.error())));
        return std::move(*content);
    }
    void bytes(io::ReadOptions = {}) && = delete;
    void bytes(io::ReadOptions = {}) const && = delete;

    [[nodiscard]] Result<Text, ContentError> text(io::ReadOptions options = {}) const & {
        auto opened = open_read(path_);
        if (!opened)
            return std::unexpected(ContentError::open_failure(std::move(opened.error())));

        File endpoint = std::move(*opened);
        std::array<std::byte, 16u * 1024u> scratch_storage{};
        MutableBytes scratch{scratch_storage};
        auto content = io::read_text(endpoint, scratch, options);
        auto closed = endpoint.close();

        if (!content) {
            std::optional<FileError> secondary_close_error;
            if (!closed)
                secondary_close_error.emplace(std::move(closed.error()));
            return std::unexpected(ContentError::read_failure(
                ContentOperation::read_text, std::move(content.error()),
                std::move(secondary_close_error)));
        }
        if (!closed)
            return std::unexpected(ContentError::close_failure(std::move(closed.error())));
        return std::move(*content);
    }
    void text(io::ReadOptions = {}) && = delete;
    void text(io::ReadOptions = {}) const && = delete;
};

// Path-valued construction adopts/copies the already checked native Path and
// performs no filesystem operation.
[[nodiscard]] inline FileRef file(Path path) noexcept { return FileRef(std::move(path)); }

// UTF-8 construction validates through Path::from_utf8, including embedded
// NUL rejection, before returning an owning FileRef.
[[nodiscard]] inline Result<FileRef, PathError> file(std::string_view path) {
    auto checked = Path::from_utf8(path);
    if (!checked)
        return std::unexpected(std::move(checked.error()));
    return FileRef(std::move(*checked));
}

// The bounded-array overload preserves interior NUL bytes while omitting the
// final C string terminator when present, matching Path::from_utf8(array).
template <std::size_t N>
    requires(N > 0)
[[nodiscard]] inline Result<FileRef, PathError> file(const char (&path)[N]) {
    auto checked = Path::from_utf8(path);
    if (!checked)
        return std::unexpected(std::move(checked.error()));
    return FileRef(std::move(*checked));
}

} // namespace cx::fs

namespace cx {

[[nodiscard]] inline fs::FileRef file(Path path) noexcept {
    return fs::file(std::move(path));
}

[[nodiscard]] inline Result<fs::FileRef, PathError> file(std::string_view path) {
    return fs::file(path);
}

template <std::size_t N>
    requires(N > 0)
[[nodiscard]] inline Result<fs::FileRef, PathError> file(const char (&path)[N]) {
    return fs::file(path);
}

} // namespace cx
