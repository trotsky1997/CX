#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_FS_BUILDING_MODULE
#include "atomic.hpp"
#include "operations.hpp"
#include "ref.hpp"
#include <cx/core/read.hpp>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>
#endif

namespace cx::fs {

enum class FileCopyFailure : std::uint8_t {
    open_source,
    source_identity,
    destination_lookup,
    open_destination,
    destination_identity,
    same_file,
    close_destination,
    read_source,
    close_source,
    replace_destination,
};

struct FileCopyReport {
    std::size_t captured;
    AtomicWriteReport replacement;
};

struct FileCopyError {
    FileCopyFailure reason;
    std::size_t consumed = 0;
    std::optional<FileError> fileCause;
    std::optional<FsError> pathCause;
    std::optional<io::ReadError<FileError>> readCause;
    std::optional<AtomicWriteError> replacementCause;
    std::optional<FileError> sourceCloseCause;
    std::optional<FileError> destinationCloseCause;

    [[nodiscard]] constexpr std::string_view code() const noexcept {
        switch (reason) {
        case FileCopyFailure::open_source: return "cx.fs.copy.open_source";
        case FileCopyFailure::source_identity: return "cx.fs.copy.source_identity";
        case FileCopyFailure::destination_lookup: return "cx.fs.copy.destination_lookup";
        case FileCopyFailure::open_destination: return "cx.fs.copy.open_destination";
        case FileCopyFailure::destination_identity: return "cx.fs.copy.destination_identity";
        case FileCopyFailure::same_file: return "cx.fs.copy.same_file";
        case FileCopyFailure::close_destination: return "cx.fs.copy.close_destination";
        case FileCopyFailure::read_source: return "cx.fs.copy.read_source";
        case FileCopyFailure::close_source: return "cx.fs.copy.close_source";
        case FileCopyFailure::replace_destination: return "cx.fs.copy.replace_destination";
        }
        return "cx.fs.copy.unknown";
    }
};

namespace detail {
inline void close_copy_source(File &source, FileCopyError &error) {
    auto closed = source.close();
    if (!closed)
        error.sourceCloseCause = closed.error();
}
inline void close_copy_destination(File &destination, FileCopyError &error) {
    auto closed = destination.close();
    if (!closed)
        error.destinationCloseCause = closed.error();
}
} // namespace detail

// Bounded whole-file capture followed by atomic namespace replacement. The
// source is read through one owned handle; no destination is truncated while
// capture is in progress. This is not an unbounded streaming or metadata copy.
[[nodiscard]] inline Result<FileCopyReport, FileCopyError>
copy_file(const Path &source, const Path &destination, io::ReadOptions options = {}) {
    auto input = open_read(source);
    if (!input) {
        FileCopyError error{FileCopyFailure::open_source};
        error.fileCause = input.error();
        return std::unexpected(std::move(error));
    }
    auto source_id = input->identity();
    if (!source_id) {
        FileCopyError error{FileCopyFailure::source_identity};
        error.fileCause = source_id.error();
        detail::close_copy_source(*input, error);
        return std::unexpected(std::move(error));
    }

    auto present = exists(destination);
    if (!present) {
        FileCopyError error{FileCopyFailure::destination_lookup};
        error.pathCause = present.error();
        detail::close_copy_source(*input, error);
        return std::unexpected(std::move(error));
    }
    if (*present) {
        auto old_target = open_read(destination);
        if (!old_target) {
            FileCopyError error{FileCopyFailure::open_destination};
            error.fileCause = old_target.error();
            detail::close_copy_source(*input, error);
            return std::unexpected(std::move(error));
        }
        auto target_id = old_target->identity();
        if (!target_id) {
            FileCopyError error{FileCopyFailure::destination_identity};
            error.fileCause = target_id.error();
            detail::close_copy_destination(*old_target, error);
            detail::close_copy_source(*input, error);
            return std::unexpected(std::move(error));
        }
        if (*target_id == *source_id) {
            FileCopyError error{FileCopyFailure::same_file};
            detail::close_copy_destination(*old_target, error);
            detail::close_copy_source(*input, error);
            return std::unexpected(std::move(error));
        }
        auto closed_target = old_target->close();
        if (!closed_target) {
            FileCopyError error{FileCopyFailure::close_destination};
            error.fileCause = closed_target.error();
            detail::close_copy_source(*input, error);
            return std::unexpected(std::move(error));
        }
    }

    std::array<std::byte, 16384> scratch{};
    auto captured = io::read_bytes(*input, scratch, options);
    if (!captured) {
        FileCopyError error{FileCopyFailure::read_source};
        error.consumed = captured.error().consumed;
        error.readCause = std::move(captured.error());
        detail::close_copy_source(*input, error);
        return std::unexpected(std::move(error));
    }
    auto closed_source = input->close();
    if (!closed_source) {
        FileCopyError error{FileCopyFailure::close_source};
        error.consumed = captured->size();
        error.fileCause = closed_source.error();
        return std::unexpected(std::move(error));
    }

    const Buffer &content = *captured;
    auto replaced = write_atomic(destination, content.bytes());
    if (!replaced) {
        FileCopyError error{FileCopyFailure::replace_destination};
        error.consumed = content.size();
        error.replacementCause = std::move(replaced.error());
        return std::unexpected(std::move(error));
    }
    return FileCopyReport{content.size(), std::move(*replaced)};
}

[[nodiscard]] inline Result<FileCopyReport, FileCopyError>
copy_file(const FileRef &source, const Path &destination, io::ReadOptions options = {}) {
    return copy_file(source.path(), destination, options);
}

} // namespace cx::fs
