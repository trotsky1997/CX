#pragma once
// SPDX-License-Identifier: Apache-2.0
// Bounded synchronous streaming atomic replacement in trusted directories.
// Stages into an exclusive TemporaryFile in the destination parent directory,
// streams through caller-supplied scratch via cx::io::transfer (no whole-body
// capture), explicitly flushes and closes the staging stream, and commits via
// same-directory native replacement without a copy or truncate fallback.
#ifndef CX_FS_BUILDING_MODULE
#include <cx/core/transfer.hpp>
#include <cx/fs/atomic.hpp>
#include <cx/fs/temporary.hpp>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string_view>
#include <utility>
#endif

namespace cx::fs {

enum class AtomicStreamFailure : std::uint8_t {
    invalid_target,
    invalid_options,
    empty_scratch,
    temporary_create,
    reader_error,
    writer_error,
    end_of_stream,
    no_progress,
    invalid_read_count,
    invalid_write_count,
    count_overflow,
    transfer_failed,
    flush_failed,
    close_failed,
    commit_failed,
};

// Result of a completed streaming atomic replacement. committed is always true
// on success and records namespace replacement completion, not disk durability.
struct AtomicStreamReport {
    std::uint64_t consumed;
    std::uint64_t accepted;
    io::TransferCompletion completion;
    bool committed = true;

    constexpr bool operator==(const AtomicStreamReport &) const noexcept = default;
};

// Typed, path-free error preserving transfer counts, pending scratch tail,
// and independent causes across staging creation, read, write, flush, close,
// native replacement, and best-effort staging cleanup.
// A failed stream may have consumed source bytes not yet accepted by the
// staging target (pending > 0); callers must not assume safe automatic resume.
template <class ReaderError> struct AtomicStreamError {
    AtomicStreamFailure reason;
    std::uint64_t consumed = 0;
    std::uint64_t accepted = 0;
    std::size_t pending = 0;
    bool progressKnown = true;
    bool committed = false;
    std::optional<io::CopyFailure> transferFailure{};
    std::optional<TemporaryError> temporaryCause{};
    std::optional<ReaderError> readerCause{};
    std::optional<FileError> writerCause{};
    std::optional<FileError> flushCause{};
    std::optional<FileError> closeCause{};
    std::optional<detail::AtomicNativeError> commitCause{};
    std::optional<TemporaryError> cleanupCause{};

    [[nodiscard]] constexpr std::string_view domain() const noexcept {
        return "cx.fs.atomic_stream";
    }

    [[nodiscard]] constexpr std::string_view code() const noexcept {
        switch (reason) {
        case AtomicStreamFailure::invalid_target:
            return "cx.fs.atomic_stream.invalid_target";
        case AtomicStreamFailure::invalid_options:
            return "cx.fs.atomic_stream.invalid_options";
        case AtomicStreamFailure::empty_scratch:
            return "cx.fs.atomic_stream.empty_scratch";
        case AtomicStreamFailure::temporary_create:
            return "cx.fs.atomic_stream.temporary_create_failed";
        case AtomicStreamFailure::reader_error:
            return "cx.fs.atomic_stream.reader_failed";
        case AtomicStreamFailure::writer_error:
            return "cx.fs.atomic_stream.writer_failed";
        case AtomicStreamFailure::end_of_stream:
            return "cx.fs.atomic_stream.end_of_stream";
        case AtomicStreamFailure::no_progress:
            return "cx.fs.atomic_stream.no_progress";
        case AtomicStreamFailure::invalid_read_count:
            return "cx.fs.atomic_stream.invalid_read_count";
        case AtomicStreamFailure::invalid_write_count:
            return "cx.fs.atomic_stream.invalid_write_count";
        case AtomicStreamFailure::count_overflow:
            return "cx.fs.atomic_stream.count_overflow";
        case AtomicStreamFailure::transfer_failed:
            return "cx.fs.atomic_stream.transfer_failed";
        case AtomicStreamFailure::flush_failed:
            return "cx.fs.atomic_stream.flush_failed";
        case AtomicStreamFailure::close_failed:
            return "cx.fs.atomic_stream.close_failed";
        case AtomicStreamFailure::commit_failed:
            return "cx.fs.atomic_stream.commit_failed";
        }
        return "cx.fs.atomic_stream.unknown";
    }

    [[nodiscard]] constexpr std::string_view message() const noexcept {
        switch (reason) {
        case AtomicStreamFailure::invalid_target:
            return "Atomic replacement target has no valid filename";
        case AtomicStreamFailure::invalid_options:
            return "Transfer options cannot specify both limit and exact";
        case AtomicStreamFailure::empty_scratch:
            return "Streaming atomic replacement requires a non-empty scratch buffer";
        case AtomicStreamFailure::temporary_create:
            return "Failed to create an exclusive staging file in destination parent";
        case AtomicStreamFailure::reader_error:
            return "Failed while reading from source stream";
        case AtomicStreamFailure::writer_error:
            return "Failed while writing to staging file";
        case AtomicStreamFailure::end_of_stream:
            return "Source stream ended before reaching exact byte count";
        case AtomicStreamFailure::no_progress:
            return "Streaming transfer made no progress";
        case AtomicStreamFailure::invalid_read_count:
            return "Reader returned an out-of-range byte count";
        case AtomicStreamFailure::invalid_write_count:
            return "Staging writer returned an out-of-range byte count";
        case AtomicStreamFailure::count_overflow:
            return "Streaming byte counter overflowed";
        case AtomicStreamFailure::transfer_failed:
            return "Streaming transfer failed";
        case AtomicStreamFailure::flush_failed:
            return "Failed to flush the staging file";
        case AtomicStreamFailure::close_failed:
            return "Failed to close the staging file";
        case AtomicStreamFailure::commit_failed:
            return "Failed to atomically replace the target";
        }
        return "Unknown streaming atomic replacement error";
    }

    constexpr bool operator==(const AtomicStreamError &) const = default;
};

namespace detail {

template <class Reader>
using stream_read_result =
    decltype(std::declval<Reader &>().read_some(std::declval<MutableBytes>()));

template <class Reader>
concept AtomicStreamReader = requires(Reader &reader, MutableBytes dst) {
    {
        reader.read_some(dst)
    } -> std::same_as<Result<io::Read, typename stream_read_result<Reader>::error_type>>;
};

[[nodiscard]] constexpr AtomicStreamFailure
map_copy_failure(io::CopyFailure reason) noexcept {
    switch (reason) {
    case io::CopyFailure::invalid_options:
        return AtomicStreamFailure::invalid_options;
    case io::CopyFailure::empty_scratch:
        return AtomicStreamFailure::empty_scratch;
    case io::CopyFailure::end_of_stream:
        return AtomicStreamFailure::end_of_stream;
    case io::CopyFailure::no_progress:
        return AtomicStreamFailure::no_progress;
    case io::CopyFailure::reader_error:
        return AtomicStreamFailure::reader_error;
    case io::CopyFailure::writer_error:
        return AtomicStreamFailure::writer_error;
    case io::CopyFailure::invalid_read_count:
        return AtomicStreamFailure::invalid_read_count;
    case io::CopyFailure::invalid_write_count:
        return AtomicStreamFailure::invalid_write_count;
    case io::CopyFailure::count_overflow:
        return AtomicStreamFailure::count_overflow;
    }
    return AtomicStreamFailure::transfer_failed;
}

template <class ReaderError>
void cleanup_atomic_stream_staging(TemporaryFile &staging,
                                   AtomicStreamError<ReaderError> &error,
                                   bool close_if_open) {
    if (close_if_open && staging.file().is_open()) {
        auto closed = staging.file().close();
        if (!closed && !error.closeCause) {
            error.closeCause = closed.error();
        }
    }
    auto removed = staging.close_and_remove();
    if (!removed) {
        error.cleanupCause = removed.error();
    }
}

} // namespace detail

// Stream bytes from reader through caller-supplied scratch into an exclusive
// staging file in target's parent directory, flush and close the staging
// stream, and commit via same-directory native replacement without a copy or
// truncate fallback.
// - Never truncates target before replacement succeeds.
// - Borrows reader and scratch until return; never closes reader.
// - Does not snapshot a concurrently changing source or promise OS disk
//   durability (flush calls std::fflush, not fsync / FlushFileBuffers).
// - Does not retry or automatically resume a failed transfer.
template <class Reader>
    requires detail::AtomicStreamReader<Reader>
[[nodiscard]] auto
write_atomic_from(const Path &target, Reader &reader, MutableBytes scratch,
                  io::TransferOptions options = {})
    -> Result<AtomicStreamReport,
              AtomicStreamError<typename detail::stream_read_result<Reader>::error_type>> {
    using ReaderError = typename detail::stream_read_result<Reader>::error_type;
    using Error = AtomicStreamError<ReaderError>;

    if (!detail::valid_atomic_target_form(target)) {
        return std::unexpected(Error{AtomicStreamFailure::invalid_target});
    }
    if (options.limit && options.exact) {
        Error error{AtomicStreamFailure::invalid_options};
        error.transferFailure = io::CopyFailure::invalid_options;
        return std::unexpected(std::move(error));
    }
    const auto ceiling = options.exact ? options.exact : options.limit;
    if (!(ceiling && *ceiling == 0) && scratch.empty()) {
        Error error{AtomicStreamFailure::empty_scratch};
        error.transferFailure = io::CopyFailure::empty_scratch;
        return std::unexpected(std::move(error));
    }

    Path staging_parent = target.parent();
    if (staging_parent.empty()) {
        auto current_dir = Path::from_utf8(".");
        if (!current_dir) {
            return std::unexpected(Error{AtomicStreamFailure::invalid_target});
        }
        staging_parent = std::move(*current_dir);
    }

    auto staging = TemporaryFile::create(staging_parent, "cx-atomic");
    if (!staging) {
        Error error{AtomicStreamFailure::temporary_create};
        error.temporaryCause = staging.error();
        return std::unexpected(std::move(error));
    }

    auto transferred = io::transfer(reader, staging->file(), scratch, options);
    if (!transferred) {
        auto &copy_err = transferred.error();
        Error error{detail::map_copy_failure(copy_err.reason)};
        error.consumed = copy_err.consumed;
        error.accepted = copy_err.accepted;
        error.pending = copy_err.pending;
        error.progressKnown = copy_err.progressKnown;
        error.transferFailure = copy_err.reason;
        error.readerCause = std::move(copy_err.readerCause);
        error.writerCause = std::move(copy_err.writerCause);
        detail::cleanup_atomic_stream_staging(*staging, error, true);
        return std::unexpected(std::move(error));
    }

    const io::TransferReport report = *transferred;

    auto flushed = staging->file().flush();
    if (!flushed) {
        Error error{AtomicStreamFailure::flush_failed};
        error.consumed = report.consumed;
        error.accepted = report.accepted;
        error.flushCause = flushed.error();
        detail::cleanup_atomic_stream_staging(*staging, error, true);
        return std::unexpected(std::move(error));
    }

    auto closed = staging->file().close();
    if (!closed) {
        Error error{AtomicStreamFailure::close_failed};
        error.consumed = report.consumed;
        error.accepted = report.accepted;
        error.closeCause = closed.error();
        detail::cleanup_atomic_stream_staging(*staging, error, false);
        return std::unexpected(std::move(error));
    }

    auto replaced = detail::atomic_replace_native(staging->path(), target);
    if (!replaced) {
        Error error{AtomicStreamFailure::commit_failed};
        error.consumed = report.consumed;
        error.accepted = report.accepted;
        error.commitCause = replaced.error();
        detail::cleanup_atomic_stream_staging(*staging, error, false);
        return std::unexpected(std::move(error));
    }

    // Replacement succeeded: disarm TemporaryFile so destruction does not
    // remove the path that was just atomically renamed onto target.
    (void)staging->release();

    return AtomicStreamReport{report.consumed, report.accepted, report.completion, true};
}

} // namespace cx::fs
