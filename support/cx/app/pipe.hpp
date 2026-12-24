#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "../core/stream.hpp"
#ifndef CX_APP_BUILDING_MODULE
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#endif

namespace cx::app {

enum class PipeErrorKind : std::uint8_t {
    create_failed,
    read_failed,
    write_failed,
    close_failed,
    broken_pipe,
    would_block,
    closed,
    moved_from,
};

enum class PipeOperation : std::uint8_t {
    none,
    create,
    read_some,
    write_some,
    close,
};

enum class PipeEndpointState : std::uint8_t {
    open,
    closed,
    moved_from,
};

enum class PipeInheritance : std::uint8_t {
    none,
    read_end,
    write_end,
    both,
};

struct PipeOptions {
    PipeInheritance inherit = PipeInheritance::none;
};

// Fixed-size owning error value with stable string codes, operation IDs,
// and optional native OS error code (errno on POSIX, GetLastError on Windows).
class PipeError {
    PipeErrorKind kind_;
    PipeOperation operation_;
    bool hasNativeCode_;
    std::int64_t nativeCode_;

  public:
    PipeError() = delete;

    constexpr explicit PipeError(PipeErrorKind kind,
                                 PipeOperation operation = PipeOperation::none) noexcept
        : kind_(kind), operation_(operation), hasNativeCode_(false), nativeCode_(0) {}

    constexpr PipeError(PipeErrorKind kind, PipeOperation operation,
                        std::int64_t nativeCode) noexcept
        : kind_(kind), operation_(operation), hasNativeCode_(true), nativeCode_(nativeCode) {}

    [[nodiscard]] static constexpr PipeError
    from_native(PipeErrorKind kind, PipeOperation operation, std::int64_t nativeCode) noexcept {
        return PipeError(kind, operation, nativeCode);
    }

    [[nodiscard]] constexpr PipeErrorKind kind() const noexcept { return kind_; }

    [[nodiscard]] constexpr PipeOperation operation_id() const noexcept { return operation_; }

    [[nodiscard]] constexpr bool has_native_code() const noexcept { return hasNativeCode_; }

    [[nodiscard]] constexpr std::optional<std::int64_t> native_code() const noexcept {
        if (!hasNativeCode_)
            return std::nullopt;
        return nativeCode_;
    }

    [[nodiscard]] constexpr std::string_view domain() const noexcept { return "cx.app.pipe"; }

    [[nodiscard]] constexpr std::string_view code() const noexcept {
        switch (kind_) {
        case PipeErrorKind::create_failed:
            return "cx.app.pipe.create_failed";
        case PipeErrorKind::read_failed:
            return "cx.app.pipe.read_failed";
        case PipeErrorKind::write_failed:
            return "cx.app.pipe.write_failed";
        case PipeErrorKind::close_failed:
            return "cx.app.pipe.close_failed";
        case PipeErrorKind::broken_pipe:
            return "cx.app.pipe.broken_pipe";
        case PipeErrorKind::would_block:
            return "cx.app.pipe.would_block";
        case PipeErrorKind::closed:
            return "cx.app.pipe.closed";
        case PipeErrorKind::moved_from:
            return "cx.app.pipe.moved_from";
        }
        return "cx.app.pipe.unknown";
    }

    [[nodiscard]] constexpr std::string_view operation() const noexcept {
        switch (operation_) {
        case PipeOperation::none:
            return "";
        case PipeOperation::create:
            return "make_pipe";
        case PipeOperation::read_some:
            return "PipeReader::read_some";
        case PipeOperation::write_some:
            return "PipeWriter::write_some";
        case PipeOperation::close:
            return "close";
        }
        return "";
    }

    constexpr bool operator==(const PipeError &) const noexcept = default;
};

struct Pipe;

// Move-only owning read endpoint of a native anonymous pipe.
class PipeReader {
    struct Impl;
    std::unique_ptr<Impl> impl_;

    explicit PipeReader(std::unique_ptr<Impl> impl) noexcept;

    friend Result<Pipe, PipeError> make_pipe(PipeOptions options);

  public:
    PipeReader() noexcept = default;
    PipeReader(const PipeReader &) = delete;
    PipeReader &operator=(const PipeReader &) = delete;
    PipeReader(PipeReader &&) noexcept;
    PipeReader &operator=(PipeReader &&) noexcept;
    ~PipeReader();

    [[nodiscard]] Result<io::Read, PipeError> read_some(MutableBytes destination) noexcept;
    [[nodiscard]] Result<void, PipeError> close() noexcept;
    [[nodiscard]] PipeEndpointState state() const noexcept;
    [[nodiscard]] bool is_open() const noexcept;
};

// Move-only owning write endpoint of a native anonymous pipe.
// Note on POSIX: write_some does not alter process-global SIGPIPE disposition.
// Writing when the read end is closed can raise SIGPIPE unless the host process
// or thread installs an appropriate signal policy, in which case write_some
// returns PipeErrorKind::broken_pipe.
class PipeWriter {
    struct Impl;
    std::unique_ptr<Impl> impl_;

    explicit PipeWriter(std::unique_ptr<Impl> impl) noexcept;

    friend Result<Pipe, PipeError> make_pipe(PipeOptions options);

  public:
    PipeWriter() noexcept = default;
    PipeWriter(const PipeWriter &) = delete;
    PipeWriter &operator=(const PipeWriter &) = delete;
    PipeWriter(PipeWriter &&) noexcept;
    PipeWriter &operator=(PipeWriter &&) noexcept;
    ~PipeWriter();

    [[nodiscard]] Result<std::size_t, PipeError> write_some(Bytes source) noexcept;
    [[nodiscard]] Result<void, PipeError> close() noexcept;
    [[nodiscard]] PipeEndpointState state() const noexcept;
    [[nodiscard]] bool is_open() const noexcept;
};

// Move-only owner of both endpoints of an anonymous pipe pair.
struct Pipe {
    PipeReader reader;
    PipeWriter writer;

    Pipe() noexcept = default;
    Pipe(PipeReader r, PipeWriter w) noexcept : reader(std::move(r)), writer(std::move(w)) {}

    Pipe(const Pipe &) = delete;
    Pipe &operator=(const Pipe &) = delete;
    Pipe(Pipe &&) noexcept = default;
    Pipe &operator=(Pipe &&) noexcept = default;
    ~Pipe() = default;

    [[nodiscard]] Result<void, PipeError> close() noexcept;
};

// Creates a native anonymous pipe pair. Handles are non-inheritable by default
// (FD_CLOEXEC on POSIX, bInheritHandle = FALSE on Windows) unless explicitly
// opted in via PipeOptions::inherit.
[[nodiscard]] Result<Pipe, PipeError> make_pipe(PipeOptions options = {});

} // namespace cx::app
