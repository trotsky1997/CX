// SPDX-License-Identifier: Apache-2.0
// Private native operations for cx::fs::write_atomic. Included by the ordinary
// two-TU wrapper and the named-module backend; never included by atomic.hpp.

#ifndef CX_FS_ATOMIC_NATIVE_HEADERS_INCLUDED
#define CX_FS_ATOMIC_NATIVE_HEADERS_INCLUDED
#include <cstdint>
#include <expected>

#if defined(__has_cpp_attribute)
#if __has_cpp_attribute(cx::unsafe)
#define CX_FS_ATOMIC_UNSAFE_FFI [[cx::unsafe("ffi")]]
#else
#define CX_FS_ATOMIC_UNSAFE_FFI
#endif
#else
#define CX_FS_ATOMIC_UNSAFE_FFI
#endif

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#include <windows.h>
#else
#include <cerrno>
#include <cstdio>
#include <sys/types.h>
#include <unistd.h>
#endif
#endif

namespace cx::fs::detail {

std::uint64_t atomic_process_id() noexcept {
#ifdef _WIN32
    DWORD process_id = 0;
    CX_FS_ATOMIC_UNSAFE_FFI {
        // SAFETY: GetCurrentProcessId has no pointer arguments and only returns
        // the current process identifier.
        process_id = ::GetCurrentProcessId();
    }
    return static_cast<std::uint64_t>(process_id);
#else
    pid_t process_id = 0;
    CX_FS_ATOMIC_UNSAFE_FFI {
        // SAFETY: getpid has no pointer arguments and only returns the current
        // process identifier.
        process_id = ::getpid();
    }
    return static_cast<std::uint64_t>(process_id);
#endif
}

Result<void, AtomicNativeError> atomic_replace_native(const Path &temporary,
                                                      const Path &target) noexcept {
#ifdef _WIN32
    BOOL ok = 0;
    DWORD error = ERROR_SUCCESS;
    CX_FS_ATOMIC_UNSAFE_FFI {
        // SAFETY: both Path values guarantee NUL-free, terminated native UTF-16
        // strings that remain alive for this synchronous call. No copy flag is
        // used, so failure never falls back to a copy operation.
        ok = ::MoveFileExW(temporary.native().c_str(), target.native().c_str(),
                           MOVEFILE_REPLACE_EXISTING);
        if (ok == 0)
            error = ::GetLastError();
    }
    if (ok == 0)
        return std::unexpected(AtomicNativeError(AtomicNativeOperation::replace, error));
#else
    int result = -1;
    int error = 0;
    CX_FS_ATOMIC_UNSAFE_FFI {
        // SAFETY: both Path values guarantee NUL-free, terminated native byte
        // strings that remain alive for this synchronous rename call. POSIX
        // rename performs a single same-filesystem namespace operation.
        result = std::rename(temporary.native().c_str(), target.native().c_str());
        if (result != 0)
            error = errno;
    }
    if (result != 0)
        return std::unexpected(AtomicNativeError(
            AtomicNativeOperation::replace, static_cast<std::uint32_t>(error)));
#endif
    return {};
}

Result<void, AtomicNativeError> atomic_remove_temporary_native(const Path &temporary) noexcept {
#ifdef _WIN32
    BOOL ok = 0;
    DWORD error = ERROR_SUCCESS;
    CX_FS_ATOMIC_UNSAFE_FFI {
        // SAFETY: temporary is the NUL-free path of the staging entry created
        // by this operation. DeleteFileW removes the entry itself and does not
        // recursively traverse a directory.
        ok = ::DeleteFileW(temporary.native().c_str());
        if (ok == 0)
            error = ::GetLastError();
    }
    if (ok == 0)
        return std::unexpected(AtomicNativeError(AtomicNativeOperation::remove_temporary, error));
#else
    int result = -1;
    int error = 0;
    CX_FS_ATOMIC_UNSAFE_FFI {
        // SAFETY: temporary is the NUL-free path of the staging entry created
        // by this operation. unlink removes this directory entry only.
        result = ::unlink(temporary.native().c_str());
        if (result != 0)
            error = errno;
    }
    if (result != 0)
        return std::unexpected(AtomicNativeError(
            AtomicNativeOperation::remove_temporary, static_cast<std::uint32_t>(error)));
#endif
    return {};
}

} // namespace cx::fs::detail

#undef CX_FS_ATOMIC_UNSAFE_FFI
