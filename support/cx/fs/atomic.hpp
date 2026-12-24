#pragma once
// SPDX-License-Identifier: Apache-2.0
// Synchronous same-directory atomic replacement for trusted directories.
#ifndef CX_FS_BUILDING_MODULE
#include <cx/core/buffer.hpp>
#include <cx/core/write.hpp>
#include <cx/fs/file.hpp>

#include <array>
#include <atomic>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#endif

namespace cx::fs {

namespace detail {

enum class AtomicNativeOperation : std::uint8_t {
    replace,
    remove_temporary,
};

// Native failure code with no associated path text. POSIX stores errno and
// Windows stores GetLastError().
class AtomicNativeError {
    AtomicNativeOperation operation_;
    std::uint32_t native_code_;

  public:
    constexpr AtomicNativeError(AtomicNativeOperation operation,
                                std::uint32_t native_code) noexcept
        : operation_(operation), native_code_(native_code) {}

    [[nodiscard]] constexpr AtomicNativeOperation operation_id() const noexcept {
        return operation_;
    }

    [[nodiscard]] constexpr std::uint32_t native_code() const noexcept { return native_code_; }

    constexpr bool operator==(const AtomicNativeError &) const noexcept = default;
};

// Defined in atomic_native.ipp and emitted by atomic_native.cpp or the
// cx.fs module backend. Platform headers remain out of this public header.
[[nodiscard]] std::uint64_t atomic_process_id() noexcept;
[[nodiscard]] Result<void, AtomicNativeError>
atomic_replace_native(const Path &temporary, const Path &target) noexcept;
[[nodiscard]] Result<void, AtomicNativeError>
atomic_remove_temporary_native(const Path &temporary) noexcept;

} // namespace detail

enum class AtomicWriteOperation : std::uint8_t {
    invalid_target,
    invalid_text,
    temporary_open,
    write,
    flush,
    close,
    commit,
    cleanup,
};

// Progress is the confirmed prefix accepted by File::write_some, independent
// of whether the destination replacement committed. accepted_bytes_known is
// false only when a writer returned an impossible count with unknown effects.
struct AtomicWriteProgress {
    std::size_t accepted_bytes;
    bool accepted_bytes_known;
    bool committed;
};

// One fixed-size cause record. At most one of its optional typed causes is
// present, except transfer write errors which retain both transfer reason and
// the underlying FileError when one exists.
class AtomicWriteCause {
    AtomicWriteOperation operation_;
    std::optional<FileError> file_error_;
    std::optional<PathError> path_error_;
    std::optional<TextError> text_error_;
    std::optional<detail::AtomicNativeError> native_error_;
    std::optional<io::TransferFailure> transfer_failure_;

  public:
    constexpr explicit AtomicWriteCause(AtomicWriteOperation operation) noexcept
        : operation_(operation) {}

    constexpr AtomicWriteCause(AtomicWriteOperation operation, FileError error) noexcept
        : operation_(operation), file_error_(error) {}

    constexpr AtomicWriteCause(AtomicWriteOperation operation, PathError error) noexcept
        : operation_(operation), path_error_(error) {}

    constexpr AtomicWriteCause(AtomicWriteOperation operation, TextError error) noexcept
        : operation_(operation), text_error_(error) {}

    constexpr AtomicWriteCause(AtomicWriteOperation operation,
                               detail::AtomicNativeError error) noexcept
        : operation_(operation), native_error_(error) {}

    constexpr AtomicWriteCause(AtomicWriteOperation operation, io::TransferFailure failure,
                               std::optional<FileError> error) noexcept
        : operation_(operation), file_error_(error), transfer_failure_(failure) {}

    [[nodiscard]] constexpr AtomicWriteOperation operation_id() const noexcept {
        return operation_;
    }

    [[nodiscard]] constexpr const FileError *file_error() const noexcept {
        return file_error_ ? &*file_error_ : nullptr;
    }

    [[nodiscard]] constexpr const PathError *path_error() const noexcept {
        return path_error_ ? &*path_error_ : nullptr;
    }

    [[nodiscard]] constexpr const TextError *text_error() const noexcept {
        return text_error_ ? &*text_error_ : nullptr;
    }

    [[nodiscard]] constexpr const detail::AtomicNativeError *native_error() const noexcept {
        return native_error_ ? &*native_error_ : nullptr;
    }

    [[nodiscard]] constexpr const io::TransferFailure *transfer_failure() const noexcept {
        return transfer_failure_ ? &*transfer_failure_ : nullptr;
    }
};

// Successful writes always report a completed replacement. The accepted byte
// count remains distinct from the commit flag and is not a durability claim.
class AtomicWriteReport {
    AtomicWriteProgress progress_;

  public:
    constexpr explicit AtomicWriteReport(std::size_t accepted_bytes) noexcept
        : progress_{accepted_bytes, true, true} {}

    [[nodiscard]] constexpr AtomicWriteProgress progress() const noexcept { return progress_; }
    [[nodiscard]] constexpr std::size_t accepted_bytes() const noexcept {
        return progress_.accepted_bytes;
    }
    [[nodiscard]] constexpr bool committed() const noexcept { return progress_.committed; }
};

// Typed, path-free error. The primary cause describes the failed operation;
// up to two additional causes retain close and temporary-removal failures from
// best-effort cleanup without replacing the primary failure.
class AtomicWriteError {
    AtomicWriteProgress progress_;
    AtomicWriteCause primary_;
    std::array<std::optional<AtomicWriteCause>, 2> additional_{};
    std::size_t additional_count_ = 0;

  public:
    constexpr AtomicWriteError(AtomicWriteProgress progress, AtomicWriteCause primary,
                               std::array<std::optional<AtomicWriteCause>, 2> additional = {},
                               std::size_t additional_count = 0) noexcept
        : progress_(progress), primary_(primary), additional_(additional),
          additional_count_(additional_count <= additional_.size() ? additional_count
                                                                    : additional_.size()) {}

    [[nodiscard]] constexpr AtomicWriteProgress progress() const noexcept { return progress_; }
    [[nodiscard]] constexpr const AtomicWriteCause &primary_cause() const noexcept {
        return primary_;
    }
    [[nodiscard]] constexpr std::size_t additional_cause_count() const noexcept {
        return additional_count_;
    }
    [[nodiscard]] constexpr const AtomicWriteCause *
    additional_cause(std::size_t index) const noexcept {
        if (index >= additional_count_)
            return nullptr;
        return &*additional_[index];
    }

    [[nodiscard]] constexpr std::string_view domain() const noexcept { return "cx.fs.atomic"; }

    [[nodiscard]] constexpr std::string_view code() const noexcept {
        switch (primary_.operation_id()) {
        case AtomicWriteOperation::invalid_target:
            return "cx.fs.atomic.invalid_target";
        case AtomicWriteOperation::invalid_text:
            return "cx.fs.atomic.invalid_text";
        case AtomicWriteOperation::temporary_open:
            return "cx.fs.atomic.temporary_open_failed";
        case AtomicWriteOperation::write:
            return "cx.fs.atomic.write_failed";
        case AtomicWriteOperation::flush:
            return "cx.fs.atomic.flush_failed";
        case AtomicWriteOperation::close:
            return "cx.fs.atomic.close_failed";
        case AtomicWriteOperation::commit:
            return "cx.fs.atomic.commit_failed";
        case AtomicWriteOperation::cleanup:
            return "cx.fs.atomic.cleanup_failed";
        }
        return "cx.fs.atomic.unknown";
    }

    [[nodiscard]] constexpr std::string_view message() const noexcept {
        switch (primary_.operation_id()) {
        case AtomicWriteOperation::invalid_target:
            return "Atomic replacement target has no valid filename";
        case AtomicWriteOperation::invalid_text:
            return "Atomic replacement text is not valid UTF-8";
        case AtomicWriteOperation::temporary_open:
            return "Failed to create an exclusive staging file";
        case AtomicWriteOperation::write:
            return "Failed to write the staging file";
        case AtomicWriteOperation::flush:
            return "Failed to flush the staging file";
        case AtomicWriteOperation::close:
            return "Failed to close the staging file";
        case AtomicWriteOperation::commit:
            return "Failed to atomically replace the target";
        case AtomicWriteOperation::cleanup:
            return "Failed to clean up the staging file";
        }
        return "Unknown atomic replacement error";
    }
};

namespace detail {

inline std::atomic<std::uint64_t> &atomic_sequence() noexcept {
    static std::atomic<std::uint64_t> sequence{0};
    return sequence;
}

inline void append_ascii(std::filesystem::path::string_type &out, std::string_view ascii) {
    for (char value : ascii)
        out.push_back(static_cast<std::filesystem::path::value_type>(value));
}

inline void append_decimal(std::filesystem::path::string_type &out, std::uint64_t value) {
    std::array<char, 32> digits{};
    const auto converted = std::to_chars(digits.data(), digits.data() + digits.size(), value);
    append_ascii(out, std::string_view(digits.data(),
                                       static_cast<std::size_t>(converted.ptr - digits.data())));
}

[[nodiscard]] inline Result<Path, PathError> atomic_temporary_path(const Path &target,
                                                                  std::uint64_t process_id,
                                                                  std::uint64_t sequence) {
    const std::filesystem::path filename = target.native().filename();
    std::filesystem::path::string_type name = filename.native();
    append_ascii(name, ".cx-atomic-");
    append_decimal(name, process_id);
    name.push_back(static_cast<std::filesystem::path::value_type>('-'));
    append_decimal(name, sequence);
    append_ascii(name, ".tmp");
    std::filesystem::path temporary = target.native().parent_path();
    temporary /= std::filesystem::path(std::move(name));
    return Path::native(std::move(temporary));
}

[[nodiscard]] inline bool valid_atomic_target_form(const Path &target) {
    if (target.empty())
        return false;
    const std::filesystem::path filename = target.native().filename();
    const auto &native_name = filename.native();
    if (native_name.empty())
        return false;
    if (native_name.size() == std::size_t{1} &&
        native_name[0] == static_cast<std::filesystem::path::value_type>('.'))
        return false;
    if (native_name.size() == std::size_t{2} &&
        native_name[0] == static_cast<std::filesystem::path::value_type>('.') &&
        native_name[1] == static_cast<std::filesystem::path::value_type>('.'))
        return false;
    return true;
}

inline void append_cause(std::array<std::optional<AtomicWriteCause>, 2> &causes,
                         std::size_t &count, AtomicWriteCause cause) noexcept {
    if (count < causes.size())
        causes[count++] = cause;
}

[[nodiscard]] inline AtomicWriteError fail_with_cleanup(
    AtomicWriteProgress progress, AtomicWriteCause primary, File *staging,
    const Path *temporary, bool close_staging) {
    std::array<std::optional<AtomicWriteCause>, 2> additional{};
    std::size_t count = 0;
    if (staging != nullptr && close_staging) {
        auto closed = staging->close();
        if (!closed)
            append_cause(additional, count,
                         AtomicWriteCause(AtomicWriteOperation::close, closed.error()));
    }
    if (temporary != nullptr) {
        auto removed = atomic_remove_temporary_native(*temporary);
        if (!removed)
            append_cause(additional, count,
                         AtomicWriteCause(AtomicWriteOperation::cleanup, removed.error()));
    }
    return AtomicWriteError(progress, primary, additional, count);
}

template <class WritePayload>
[[nodiscard]] inline Result<AtomicWriteReport, AtomicWriteError>
write_atomic_impl(const Path &target, std::size_t source_size, WritePayload &&write_payload) {
    if (!valid_atomic_target_form(target)) {
        return std::unexpected(AtomicWriteError(
            AtomicWriteProgress{0, true, false},
            AtomicWriteCause(AtomicWriteOperation::invalid_target)));
    }

    constexpr std::size_t collision_attempts = 32;
    const std::uint64_t process_id = atomic_process_id();
    std::optional<File> staging;
    std::optional<FileError> last_open_error;
    Path temporary_path;
    for (std::size_t attempt = 0; attempt < collision_attempts; ++attempt) {
        const std::uint64_t sequence = atomic_sequence().fetch_add(1, std::memory_order_relaxed);
        auto candidate = atomic_temporary_path(target, process_id, sequence);
        if (!candidate) {
            return std::unexpected(AtomicWriteError(
                AtomicWriteProgress{0, true, false},
                AtomicWriteCause(AtomicWriteOperation::temporary_open, candidate.error())));
        }
        auto opened = open_write(*candidate, WriteMode::create_new);
        if (!opened) {
            last_open_error = opened.error();
            continue;
        }
        temporary_path = std::move(*candidate);
        staging.emplace(std::move(*opened));
        break;
    }
    if (!staging) {
        const FileError cause = last_open_error.value_or(
            FileError(FileErrorCode::open_failed, FileOperation::open_write));
        return std::unexpected(AtomicWriteError(
            AtomicWriteProgress{0, true, false},
            AtomicWriteCause(AtomicWriteOperation::temporary_open, cause)));
    }

    auto written = std::forward<WritePayload>(write_payload)(*staging);
    if (!written) {
        const auto &transfer = written.error();
        AtomicWriteProgress progress{transfer.transferred, transfer.progressKnown, false};
        AtomicWriteCause primary(AtomicWriteOperation::write, transfer.reason, transfer.cause);
        return std::unexpected(
            fail_with_cleanup(progress, primary, &*staging, &temporary_path, true));
    }

    auto flushed = staging->flush();
    if (!flushed) {
        AtomicWriteProgress progress{*written, true, false};
        AtomicWriteCause primary(AtomicWriteOperation::flush, flushed.error());
        return std::unexpected(
            fail_with_cleanup(progress, primary, &*staging, &temporary_path, true));
    }

    auto closed = staging->close();
    if (!closed) {
        AtomicWriteProgress progress{*written, true, false};
        AtomicWriteCause primary(AtomicWriteOperation::close, closed.error());
        return std::unexpected(
            fail_with_cleanup(progress, primary, &*staging, &temporary_path, false));
    }

    auto replaced = atomic_replace_native(temporary_path, target);
    if (!replaced) {
        AtomicWriteProgress progress{*written, true, false};
        AtomicWriteCause primary(AtomicWriteOperation::commit, replaced.error());
        return std::unexpected(
            fail_with_cleanup(progress, primary, nullptr, &temporary_path, false));
    }

    return AtomicWriteReport(*written);
}

} // namespace detail

// Replace target with the exact source bytes. A same-directory staging file is
// exclusively created, fully written, flushed and closed before native rename.
[[nodiscard]] inline Result<AtomicWriteReport, AtomicWriteError>
write_atomic(const Path &target, Bytes source) {
    auto write_payload = [source](File &staging) { return io::write_all(staging, source); };
    return detail::write_atomic_impl(target, source.size(), write_payload);
}

// Text overloads preserve the validated UTF-8 bytes, including embedded NUL.
[[nodiscard]] inline Result<AtomicWriteReport, AtomicWriteError>
write_atomic(const Path &target, TextView source) {
    auto write_payload = [source](File &staging) { return io::write_text(staging, source); };
    return detail::write_atomic_impl(target, source.byte_size(), write_payload);
}

[[nodiscard]] inline Result<AtomicWriteReport, AtomicWriteError>
write_atomic(const Path &target, const Text &source) {
    auto write_payload = [&source](File &staging) { return io::write_text(staging, source); };
    return detail::write_atomic_impl(target, source.byte_size(), write_payload);
}

[[nodiscard]] inline Result<AtomicWriteReport, AtomicWriteError>
write_atomic(const Path &target, const Buffer &source) {
    const Bytes bytes = source.bytes();
    auto write_payload = [bytes](File &staging) { return io::write_all(staging, bytes); };
    return detail::write_atomic_impl(target, bytes.size(), write_payload);
}

// Bounded arrays remove one final C terminator and preserve interior NULs.
// UTF-8 is checked before the implementation can create a staging file.
template <std::size_t N>
    requires(N > 0)
[[nodiscard]] inline Result<AtomicWriteReport, AtomicWriteError>
write_atomic(const Path &target, const char (&source)[N]) {
    const std::size_t size = source[N - 1] == '\0' ? N - 1 : N;
    auto text = TextView::check(std::string_view(source, size));
    if (!text) {
        return std::unexpected(AtomicWriteError(
            AtomicWriteProgress{0, true, false},
            AtomicWriteCause(AtomicWriteOperation::invalid_text, text.error())));
    }
    return write_atomic(target, *text);
}

} // namespace cx::fs
