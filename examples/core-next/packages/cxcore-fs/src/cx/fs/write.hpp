#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_FS_BUILDING_MODULE
#include "file.hpp"
#include <cx/core/owned_text.hpp>
#include <cx/core/buffer.hpp>
#include <cx/core/stream.hpp>
#include <concepts>
#include <optional>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>
#endif

namespace cx::fs {

enum class FileWriteFailure : std::uint8_t {
    invalid_utf8,
    open_failed,
    write_failed,
    flush_failed,
    close_failed,
};

struct FileWriteReport {
    // Accepted by the stdio endpoint, successfully flushed and closed.
    // This count does not promise OS/device durability.
    std::size_t accepted;
};

// Operation-specific error: keeps both the primary operation and a secondary
// close failure. Contains no path, text, file bytes or borrowed diagnostics.
struct FileWriteError {
    FileWriteFailure reason;
    std::size_t accepted = 0;
    bool progressKnown = true;
    // Conservatively true once open succeeded: truncate can discard old data,
    // and any mode can create a file even when no byte was accepted.
    bool targetMayHaveChanged = false;
    std::optional<FileError> fileCause;
    std::optional<io::TransferError<FileError>> writeCause;
    std::optional<TextError> textCause;
    std::optional<FileError> closeCause;

    [[nodiscard]] constexpr std::string_view code() const noexcept {
        switch (reason) {
        case FileWriteFailure::invalid_utf8:
            return "cx.text.invalid_utf8";
        case FileWriteFailure::open_failed:
            return "cx.fs.write.open_failed";
        case FileWriteFailure::write_failed:
            return "cx.fs.write.write_failed";
        case FileWriteFailure::flush_failed:
            return "cx.fs.write.flush_failed";
        case FileWriteFailure::close_failed:
            return "cx.fs.write.close_failed";
        }
        return "cx.fs.write.unknown";
    }

    [[nodiscard]] constexpr std::string_view domain() const noexcept { return "cx.fs"; }
};

namespace detail {

inline void close_after_write_failure(File &file, FileWriteError &error) {
    auto closed = file.close();
    if (!closed)
        error.closeCause = closed.error();
}

} // namespace detail

// Direct synchronous writing owns the opened File until it has been closed.
// It deliberately reports direct-write effects; use write_atomic for staged
// replacement. A zero-length truncate still opens/truncates the destination.
[[nodiscard]] inline Result<FileWriteReport, FileWriteError>
write_bytes(const Path &destination, Bytes source, WriteMode mode = WriteMode::truncate) {
    auto output = open_write(destination, mode);
    if (!output) {
        FileWriteError error{FileWriteFailure::open_failed};
        error.fileCause = output.error();
        return std::unexpected(std::move(error));
    }

    auto written = io::write_all(*output, source);
    if (!written) {
        FileWriteError error{FileWriteFailure::write_failed};
        error.accepted = written.error().transferred;
        error.progressKnown = written.error().progressKnown;
        error.targetMayHaveChanged = true;
        error.writeCause = std::move(written.error());
        detail::close_after_write_failure(*output, error);
        return std::unexpected(std::move(error));
    }

    auto flushed = output->flush();
    if (!flushed) {
        FileWriteError error{FileWriteFailure::flush_failed};
        error.accepted = *written;
        error.targetMayHaveChanged = true;
        error.fileCause = flushed.error();
        detail::close_after_write_failure(*output, error);
        return std::unexpected(std::move(error));
    }

    auto closed = output->close();
    if (!closed) {
        FileWriteError error{FileWriteFailure::close_failed};
        error.accepted = *written;
        error.targetMayHaveChanged = true;
        error.fileCause = closed.error();
        return std::unexpected(std::move(error));
    }
    return FileWriteReport{*written};
}

[[nodiscard]] inline Result<FileWriteReport, FileWriteError>
write_bytes(const Path &destination, const Buffer &source,
            WriteMode mode = WriteMode::truncate) {
    return write_bytes(destination, source.bytes(), mode);
}

[[nodiscard]] inline Result<FileWriteReport, FileWriteError>
write_text(const Path &destination, TextView source,
           WriteMode mode = WriteMode::truncate) {
    const auto text = source.utf8();
    return write_bytes(destination, std::as_bytes(std::span<const char>(text)), mode);
}

[[nodiscard]] inline Result<FileWriteReport, FileWriteError>
write_text(const Path &destination, const Text &source,
           WriteMode mode = WriteMode::truncate) {
    const auto text = source.utf8();
    return write_bytes(destination, std::as_bytes(std::span<const char>(text)), mode);
}

// Only an explicit string_view is accepted by this overload. A pointer must
// first provide its length; it cannot trigger an implicit unbounded scan.
template <class View>
    requires std::same_as<std::remove_cvref_t<View>, std::string_view>
[[nodiscard]] inline Result<FileWriteReport, FileWriteError>
write_text(const Path &destination, View &&source,
           WriteMode mode = WriteMode::truncate) {
    auto checked = TextView::check(source);
    if (!checked) {
        FileWriteError error{FileWriteFailure::invalid_utf8};
        error.textCause = checked.error();
        return std::unexpected(std::move(error));
    }
    return write_text(destination, *checked, mode);
}

// Preserve array length and embedded NUL through the existing bounded text
// factory. Text validity is established before opening or truncating a file.
template <std::size_t N>
[[nodiscard]] inline Result<FileWriteReport, FileWriteError>
write_text(const Path &destination, const char (&source)[N],
           WriteMode mode = WriteMode::truncate) {
    auto checked = TextView::check(source);
    if (!checked) {
        FileWriteError error{FileWriteFailure::invalid_utf8};
        error.textCause = checked.error();
        return std::unexpected(std::move(error));
    }
    return write_text(destination, *checked, mode);
}

} // namespace cx::fs
