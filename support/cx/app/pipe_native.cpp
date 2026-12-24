// SPDX-License-Identifier: Apache-2.0
#include "pipe.hpp"

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <utility>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace cx::app {

namespace {

constexpr std::size_t max_io_chunk =
    static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());

[[nodiscard]] constexpr bool inherit_read(PipeInheritance inherit) noexcept {
    return inherit == PipeInheritance::read_end || inherit == PipeInheritance::both;
}

[[nodiscard]] constexpr bool inherit_write(PipeInheritance inherit) noexcept {
    return inherit == PipeInheritance::write_end || inherit == PipeInheritance::both;
}

#if defined(_WIN32)

class UniqueNativeHandle {
    HANDLE handle_ = INVALID_HANDLE_VALUE;

  public:
    UniqueNativeHandle() noexcept = default;
    explicit UniqueNativeHandle(HANDLE handle) noexcept : handle_(handle) {}

    UniqueNativeHandle(const UniqueNativeHandle &) = delete;
    UniqueNativeHandle &operator=(const UniqueNativeHandle &) = delete;

    UniqueNativeHandle(UniqueNativeHandle &&other) noexcept
        : handle_(std::exchange(other.handle_, INVALID_HANDLE_VALUE)) {}

    UniqueNativeHandle &operator=(UniqueNativeHandle &&other) noexcept {
        if (this != &other) {
            reset();
            handle_ = std::exchange(other.handle_, INVALID_HANDLE_VALUE);
        }
        return *this;
    }

    ~UniqueNativeHandle() { reset(); }

    [[nodiscard]] bool valid() const noexcept {
        return handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE;
    }

    [[nodiscard]] HANDLE get() const noexcept { return handle_; }

    [[nodiscard]] Result<void, PipeError> close_checked() noexcept {
        if (!valid()) {
            handle_ = INVALID_HANDLE_VALUE;
            return {};
        }
        const HANDLE h = std::exchange(handle_, INVALID_HANDLE_VALUE);
        if (!::CloseHandle(h)) {
            const DWORD err = ::GetLastError();
            return std::unexpected(PipeError::from_native(
                PipeErrorKind::close_failed, PipeOperation::close, static_cast<std::int64_t>(err)));
        }
        return {};
    }

    void reset() noexcept {
        if (valid()) {
            const HANDLE h = std::exchange(handle_, INVALID_HANDLE_VALUE);
            ::CloseHandle(h);
        } else {
            handle_ = INVALID_HANDLE_VALUE;
        }
    }
};

[[nodiscard]] Result<void, PipeError> set_handle_inherit(HANDLE handle, bool inherit) noexcept {
    if (!::SetHandleInformation(handle, HANDLE_FLAG_INHERIT, inherit ? HANDLE_FLAG_INHERIT : 0)) {
        const DWORD err = ::GetLastError();
        return std::unexpected(PipeError::from_native(
            PipeErrorKind::create_failed, PipeOperation::create, static_cast<std::int64_t>(err)));
    }
    return {};
}

[[nodiscard]] Result<std::pair<UniqueNativeHandle, UniqueNativeHandle>, PipeError>
create_native_pipe(PipeOptions options) noexcept {
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = nullptr;
    sa.bInheritHandle = FALSE;

    HANDLE rawRead = INVALID_HANDLE_VALUE;
    HANDLE rawWrite = INVALID_HANDLE_VALUE;
    if (!::CreatePipe(&rawRead, &rawWrite, &sa, 0)) {
        const DWORD err = ::GetLastError();
        return std::unexpected(PipeError::from_native(
            PipeErrorKind::create_failed, PipeOperation::create, static_cast<std::int64_t>(err)));
    }

    UniqueNativeHandle readEnd(rawRead);
    UniqueNativeHandle writeEnd(rawWrite);

    if (inherit_read(options.inherit)) {
        if (auto res = set_handle_inherit(readEnd.get(), true); !res) {
            return std::unexpected(res.error());
        }
    }
    if (inherit_write(options.inherit)) {
        if (auto res = set_handle_inherit(writeEnd.get(), true); !res) {
            return std::unexpected(res.error());
        }
    }

    return std::pair<UniqueNativeHandle, UniqueNativeHandle>{std::move(readEnd), std::move(writeEnd)};
}

#else

class UniqueNativeHandle {
    int fd_ = -1;

  public:
    UniqueNativeHandle() noexcept = default;
    explicit UniqueNativeHandle(int fd) noexcept : fd_(fd) {}

    UniqueNativeHandle(const UniqueNativeHandle &) = delete;
    UniqueNativeHandle &operator=(const UniqueNativeHandle &) = delete;

    UniqueNativeHandle(UniqueNativeHandle &&other) noexcept
        : fd_(std::exchange(other.fd_, -1)) {}

    UniqueNativeHandle &operator=(UniqueNativeHandle &&other) noexcept {
        if (this != &other) {
            reset();
            fd_ = std::exchange(other.fd_, -1);
        }
        return *this;
    }

    ~UniqueNativeHandle() { reset(); }

    [[nodiscard]] bool valid() const noexcept { return fd_ >= 0; }
    [[nodiscard]] int get() const noexcept { return fd_; }

    [[nodiscard]] Result<void, PipeError> close_checked() noexcept {
        if (!valid()) {
            fd_ = -1;
            return {};
        }
        const int fd = std::exchange(fd_, -1);
        // Do not retry ::close on EINTR; the descriptor may already be closed or reused.
        if (::close(fd) != 0) {
            const int err = errno;
            return std::unexpected(PipeError::from_native(
                PipeErrorKind::close_failed, PipeOperation::close, static_cast<std::int64_t>(err)));
        }
        return {};
    }

    void reset() noexcept {
        if (valid()) {
            const int fd = std::exchange(fd_, -1);
            ::close(fd);
        } else {
            fd_ = -1;
        }
    }
};

[[nodiscard]] Result<void, PipeError> set_cloexec(int fd, bool enable) noexcept {
    int flags = 0;
    for (;;) {
        flags = ::fcntl(fd, F_GETFD);
        if (flags >= 0) {
            break;
        }
        const int err = errno;
        if (err == EINTR) {
            continue;
        }
        return std::unexpected(PipeError::from_native(
            PipeErrorKind::create_failed, PipeOperation::create, static_cast<std::int64_t>(err)));
    }

    const int desired = enable ? (flags | FD_CLOEXEC) : (flags & ~FD_CLOEXEC);
    if (desired == flags) {
        return {};
    }

    for (;;) {
        if (::fcntl(fd, F_SETFD, desired) == 0) {
            return {};
        }
        const int err = errno;
        if (err == EINTR) {
            continue;
        }
        return std::unexpected(PipeError::from_native(
            PipeErrorKind::create_failed, PipeOperation::create, static_cast<std::int64_t>(err)));
    }
}

[[nodiscard]] Result<std::pair<UniqueNativeHandle, UniqueNativeHandle>, PipeError>
create_native_pipe(PipeOptions options) noexcept {
    int fds[2]{-1, -1};
    bool usedPipe2 = false;

#if defined(__linux__) || defined(__FreeBSD__) || defined(__NetBSD__) || defined(__OpenBSD__) || \
    defined(__DragonFly__) || (defined(_POSIX_C_SOURCE) && _POSIX_C_SOURCE >= 202405L)
    for (;;) {
        if (::pipe2(fds, O_CLOEXEC) == 0) {
            usedPipe2 = true;
            break;
        }
        const int err = errno;
        if (err == EINTR) {
            continue;
        }
        if (err == ENOSYS) {
            break;
        }
        return std::unexpected(PipeError::from_native(
            PipeErrorKind::create_failed, PipeOperation::create, static_cast<std::int64_t>(err)));
    }
#endif

    if (!usedPipe2) {
        for (;;) {
            if (::pipe(fds) == 0) {
                break;
            }
            const int err = errno;
            if (err == EINTR) {
                continue;
            }
            return std::unexpected(PipeError::from_native(
                PipeErrorKind::create_failed, PipeOperation::create, static_cast<std::int64_t>(err)));
        }
    }

    UniqueNativeHandle readEnd(fds[0]);
    UniqueNativeHandle writeEnd(fds[1]);

    const bool cloexecRead = !inherit_read(options.inherit);
    const bool cloexecWrite = !inherit_write(options.inherit);

    if (!usedPipe2 || !cloexecRead) {
        if (auto res = set_cloexec(readEnd.get(), cloexecRead); !res) {
            return std::unexpected(res.error());
        }
    }
    if (!usedPipe2 || !cloexecWrite) {
        if (auto res = set_cloexec(writeEnd.get(), cloexecWrite); !res) {
            return std::unexpected(res.error());
        }
    }

    return std::pair<UniqueNativeHandle, UniqueNativeHandle>{std::move(readEnd), std::move(writeEnd)};
}

#endif

template <class Impl>
[[nodiscard]] PipeEndpointState endpoint_state(const std::unique_ptr<Impl> &impl) noexcept {
    if (!impl) {
        return PipeEndpointState::moved_from;
    }
    if (impl->closed || !impl->handle.valid()) {
        return PipeEndpointState::closed;
    }
    return PipeEndpointState::open;
}

template <class Impl>
[[nodiscard]] Result<void, PipeError> close_endpoint(std::unique_ptr<Impl> &impl) noexcept {
    if (!impl || impl->closed) {
        return {};
    }
    impl->closed = true;
    return impl->handle.close_checked();
}

[[nodiscard]] std::optional<PipeError> check_open_state(PipeEndpointState state,
                                                      PipeOperation op) noexcept {
    switch (state) {
    case PipeEndpointState::open:
        return std::nullopt;
    case PipeEndpointState::closed:
        return PipeError(PipeErrorKind::closed, op);
    case PipeEndpointState::moved_from:
        return PipeError(PipeErrorKind::moved_from, op);
    }
    return PipeError(PipeErrorKind::closed, op);
}

} // namespace

struct PipeReader::Impl {
    UniqueNativeHandle handle;
    bool closed = false;

    explicit Impl(UniqueNativeHandle h) noexcept : handle(std::move(h)) {}
};

struct PipeWriter::Impl {
    UniqueNativeHandle handle;
    bool closed = false;

    explicit Impl(UniqueNativeHandle h) noexcept : handle(std::move(h)) {}
};

PipeReader::PipeReader(std::unique_ptr<Impl> impl) noexcept : impl_(std::move(impl)) {}
PipeReader::PipeReader(PipeReader &&) noexcept = default;
PipeReader &PipeReader::operator=(PipeReader &&) noexcept = default;
PipeReader::~PipeReader() = default;

PipeWriter::PipeWriter(std::unique_ptr<Impl> impl) noexcept : impl_(std::move(impl)) {}
PipeWriter::PipeWriter(PipeWriter &&) noexcept = default;
PipeWriter &PipeWriter::operator=(PipeWriter &&) noexcept = default;
PipeWriter::~PipeWriter() = default;

PipeEndpointState PipeReader::state() const noexcept { return endpoint_state(impl_); }
bool PipeReader::is_open() const noexcept { return state() == PipeEndpointState::open; }
Result<void, PipeError> PipeReader::close() noexcept { return close_endpoint(impl_); }

PipeEndpointState PipeWriter::state() const noexcept { return endpoint_state(impl_); }
bool PipeWriter::is_open() const noexcept { return state() == PipeEndpointState::open; }
Result<void, PipeError> PipeWriter::close() noexcept { return close_endpoint(impl_); }

Result<io::Read, PipeError> PipeReader::read_some(MutableBytes destination) noexcept {
    if (auto err = check_open_state(state(), PipeOperation::read_some)) {
        return std::unexpected(*err);
    }
    if (destination.empty()) {
        return io::Read{0, false};
    }

    const std::size_t toRead = std::min(destination.size(), max_io_chunk);

#if defined(_WIN32)
    DWORD bytesRead = 0;
    if (!::ReadFile(impl_->handle.get(), destination.data(), static_cast<DWORD>(toRead),
                    &bytesRead, nullptr)) {
        const DWORD err = ::GetLastError();
        if (err == ERROR_BROKEN_PIPE) {
            return io::Read{0, true};
        }
        return std::unexpected(PipeError::from_native(
            PipeErrorKind::read_failed, PipeOperation::read_some, static_cast<std::int64_t>(err)));
    }
    return io::Read{static_cast<std::size_t>(bytesRead), false};
#else
    for (;;) {
        const ssize_t n = ::read(impl_->handle.get(), destination.data(), toRead);
        if (n > 0) {
            return io::Read{static_cast<std::size_t>(n), false};
        }
        if (n == 0) {
            return io::Read{0, true};
        }
        const int err = errno;
        if (err == EINTR) {
            continue;
        }
        if (err == EAGAIN || err == EWOULDBLOCK) {
            return std::unexpected(PipeError::from_native(
                PipeErrorKind::would_block, PipeOperation::read_some,
                static_cast<std::int64_t>(err)));
        }
        return std::unexpected(PipeError::from_native(
            PipeErrorKind::read_failed, PipeOperation::read_some, static_cast<std::int64_t>(err)));
    }
#endif
}

Result<std::size_t, PipeError> PipeWriter::write_some(Bytes source) noexcept {
    if (auto err = check_open_state(state(), PipeOperation::write_some)) {
        return std::unexpected(*err);
    }
    if (source.empty()) {
        return std::size_t{0};
    }

    const std::size_t toWrite = std::min(source.size(), max_io_chunk);

#if defined(_WIN32)
    DWORD bytesWritten = 0;
    if (!::WriteFile(impl_->handle.get(), source.data(), static_cast<DWORD>(toWrite),
                     &bytesWritten, nullptr)) {
        if (bytesWritten > 0 && static_cast<std::size_t>(bytesWritten) <= toWrite) {
            return static_cast<std::size_t>(bytesWritten);
        }
        const DWORD err = ::GetLastError();
        const PipeErrorKind kind =
            (err == ERROR_BROKEN_PIPE || err == ERROR_NO_DATA)
                ? PipeErrorKind::broken_pipe
                : PipeErrorKind::write_failed;
        return std::unexpected(PipeError::from_native(
            kind, PipeOperation::write_some, static_cast<std::int64_t>(err)));
    }
    return static_cast<std::size_t>(bytesWritten);
#else
    for (;;) {
        const ssize_t n = ::write(impl_->handle.get(), source.data(), toWrite);
        if (n >= 0) {
            return static_cast<std::size_t>(n);
        }
        const int err = errno;
        if (err == EINTR) {
            continue;
        }
        if (err == EPIPE) {
            return std::unexpected(PipeError::from_native(
                PipeErrorKind::broken_pipe, PipeOperation::write_some,
                static_cast<std::int64_t>(err)));
        }
        if (err == EAGAIN || err == EWOULDBLOCK) {
            return std::unexpected(PipeError::from_native(
                PipeErrorKind::would_block, PipeOperation::write_some,
                static_cast<std::int64_t>(err)));
        }
        return std::unexpected(PipeError::from_native(
            PipeErrorKind::write_failed, PipeOperation::write_some,
            static_cast<std::int64_t>(err)));
    }
#endif
}

Result<void, PipeError> Pipe::close() noexcept {
    auto readRes = reader.close();
    auto writeRes = writer.close();
    if (!readRes) {
        return readRes;
    }
    return writeRes;
}

Result<Pipe, PipeError> make_pipe(PipeOptions options) {
    auto handles = create_native_pipe(options);
    if (!handles) {
        return std::unexpected(handles.error());
    }

    auto readerImpl = std::make_unique<PipeReader::Impl>(std::move(handles->first));
    auto writerImpl = std::make_unique<PipeWriter::Impl>(std::move(handles->second));

    return Pipe(PipeReader(std::move(readerImpl)), PipeWriter(std::move(writerImpl)));
}

} // namespace cx::app
