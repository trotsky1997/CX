// SPDX-License-Identifier: Apache-2.0
#include <cx/fs/durable.hpp>

#include <cstdint>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

#if defined(__has_cpp_attribute)
#if __has_cpp_attribute(cx::unsafe)
#define CX_DURABLE_UNSAFE_FFI [[cx::unsafe("ffi")]]
#else
#define CX_DURABLE_UNSAFE_FFI
#endif
#else
#define CX_DURABLE_UNSAFE_FFI
#endif

namespace cx::fs {
namespace {

#ifdef _WIN32
class NativeHandle {
    HANDLE handle_ = INVALID_HANDLE_VALUE;
  public:
    explicit NativeHandle(HANDLE h) noexcept : handle_(h) {}
    NativeHandle(const NativeHandle &) = delete;
    NativeHandle &operator=(const NativeHandle &) = delete;
    ~NativeHandle() {
        if (handle_ != INVALID_HANDLE_VALUE && handle_ != nullptr) {
            CX_DURABLE_UNSAFE_FFI {
                // SAFETY: this object uniquely owns a valid CreateFileW handle.
                (void)::CloseHandle(handle_);
            }
        }
    }
    [[nodiscard]] HANDLE get() const noexcept { return handle_; }
};
#else
class NativeHandle {
    int fd_ = -1;
  public:
    explicit NativeHandle(int fd) noexcept : fd_(fd) {}
    NativeHandle(const NativeHandle &) = delete;
    NativeHandle &operator=(const NativeHandle &) = delete;
    ~NativeHandle() {
        if (fd_ >= 0) {
            CX_DURABLE_UNSAFE_FFI {
                // SAFETY: this object uniquely owns the descriptor returned by open.
                (void)::close(fd_);
            }
        }
    }
    [[nodiscard]] int get() const noexcept { return fd_; }
};
#endif

[[nodiscard]] std::uint32_t native_error() noexcept {
#ifdef _WIN32
    CX_DURABLE_UNSAFE_FFI {
        // SAFETY: GetLastError has no pointer arguments and is thread-local.
        return static_cast<std::uint32_t>(::GetLastError());
    }
#else
    return static_cast<std::uint32_t>(errno);
#endif
}

} // namespace

Result<void, DurableError> sync_file(const Path &path) {
    if (path.empty())
        return std::unexpected(DurableError{DurableOperation::sync_file, 0});
#ifdef _WIN32
    HANDLE raw = INVALID_HANDLE_VALUE;
    CX_DURABLE_UNSAFE_FFI {
        // SAFETY: Path guarantees a NUL-free native UTF-16 path. The handle is
        // opened for flushing and shared for concurrent readers and writers.
        raw = ::CreateFileW(path.native().c_str(), GENERIC_READ | GENERIC_WRITE,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    }
    if (raw == INVALID_HANDLE_VALUE)
        return std::unexpected(DurableError{DurableOperation::sync_file, native_error()});
    NativeHandle handle(raw);
    BOOL ok = FALSE;
    CX_DURABLE_UNSAFE_FFI {
        // SAFETY: handle owns the live handle returned by CreateFileW.
        ok = ::FlushFileBuffers(handle.get());
    }
    if (!ok)
        return std::unexpected(DurableError{DurableOperation::sync_file, native_error()});
    return {};
#else
    int raw = -1;
    CX_DURABLE_UNSAFE_FFI {
        // SAFETY: Path guarantees NUL-free native bytes; open receives a valid
        // NUL-terminated path and requests no content modification.
        raw = ::open(path.native().c_str(), O_RDONLY
#ifdef O_CLOEXEC
                     | O_CLOEXEC
#endif
        );
    }
    if (raw < 0)
        return std::unexpected(DurableError{DurableOperation::sync_file, native_error()});
    NativeHandle handle(raw);
    int rc = -1;
    CX_DURABLE_UNSAFE_FFI {
        // SAFETY: handle owns a live descriptor returned by open.
        rc = ::fsync(handle.get());
    }
    if (rc != 0)
        return std::unexpected(DurableError{DurableOperation::sync_file, native_error()});
    return {};
#endif
}

Result<void, DurableError> sync_directory(const Path &path) {
#ifdef _WIN32
    (void)path;
    return std::unexpected(DurableError{DurableOperation::sync_directory, 0, true});
#else
    if (path.empty())
        return std::unexpected(DurableError{DurableOperation::sync_directory, 0});
    int raw = -1;
    CX_DURABLE_UNSAFE_FFI {
        // SAFETY: Path guarantees NUL-free native bytes. O_DIRECTORY, when
        // available, ensures the opened descriptor denotes a directory.
        raw = ::open(path.native().c_str(), O_RDONLY
#ifdef O_CLOEXEC
                     | O_CLOEXEC
#endif
#ifdef O_DIRECTORY
                     | O_DIRECTORY
#endif
        );
    }
    if (raw < 0)
        return std::unexpected(DurableError{DurableOperation::sync_directory, native_error()});
    NativeHandle handle(raw);
    int rc = -1;
    CX_DURABLE_UNSAFE_FFI {
        // SAFETY: handle owns a live directory descriptor returned by open.
        rc = ::fsync(handle.get());
    }
    if (rc != 0)
        return std::unexpected(DurableError{DurableOperation::sync_directory, native_error()});
    return {};
#endif
}

} // namespace cx::fs

#undef CX_DURABLE_UNSAFE_FFI
