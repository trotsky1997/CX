// SPDX-License-Identifier: Apache-2.0
// Out-of-line native File::identity() implementation.
// Included by support/cx/fs/file_identity.cpp (and future cx.fs module
// implementation wrappers) so platform headers and Win32 macros never leak
// into consumers of support/cx/fs/file.hpp.

#ifndef CX_FS_IDENTITY_HEADERS_INCLUDED
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <span>
#include <type_traits>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#if !defined(_WIN32_WINNT) || _WIN32_WINNT < 0x0602
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0602
#endif
#include <io.h>
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif
#endif

#if defined(__has_cpp_attribute)
#if __has_cpp_attribute(cx::unsafe)
#define CX_FS_IDENTITY_UNSAFE_FFI [[cx::unsafe("ffi")]]
#else
#define CX_FS_IDENTITY_UNSAFE_FFI
#endif
#else
#define CX_FS_IDENTITY_UNSAFE_FFI
#endif

namespace cx::fs {

Result<FileIdentity, FileError> File::identity() const & {
    if (!handle_ || mode_ == FileMode::closed) {
        return std::unexpected(FileError{FileErrorCode::closed, FileOperation::identity});
    }

    std::FILE *const fp = handle_.get();
    if (fp == nullptr) {
        return std::unexpected(FileError{FileErrorCode::closed, FileOperation::identity});
    }

#ifdef _WIN32
    static_assert(sizeof(std::intptr_t) == sizeof(HANDLE),
                  "Win32 HANDLE must match std::intptr_t width");

    int fd = -1;
    std::intptr_t osf = static_cast<std::intptr_t>(-1);
    FILE_ID_INFO info{};
    BOOL ok = 0;
    DWORD last_err = 0;

    CX_FS_IDENTITY_UNSAFE_FFI {
        // SAFETY: fp is a live owned FILE* from an open cx::fs::File.
        // _fileno and _get_osfhandle borrow the CRT/Win32 handle synchronously
        // without closing or altering stream mode, cursor, buffered data,
        // pending error indicators, or access permissions.
        // GetFileInformationByHandleEx writes at most sizeof(FILE_ID_INFO)
        // into info, and ok is checked before reading info.
        fd = ::_fileno(fp);
        if (fd >= 0) {
            osf = ::_get_osfhandle(fd);
            if (osf != static_cast<std::intptr_t>(-1) && osf != static_cast<std::intptr_t>(0)) {
                const HANDLE h = std::bit_cast<HANDLE>(osf);
                ok = ::GetFileInformationByHandleEx(h, FileIdInfo, &info,
                                                    static_cast<DWORD>(sizeof(info)));
                if (ok == 0) {
                    last_err = ::GetLastError();
                }
            }
        }
    }

    if (fd < 0 || osf == static_cast<std::intptr_t>(-1) || osf == static_cast<std::intptr_t>(0)) {
        return std::unexpected(FileError{FileErrorCode::identity_failed, FileOperation::identity});
    }
    if (ok == 0) {
        if (last_err == ERROR_INVALID_FUNCTION || last_err == ERROR_NOT_SUPPORTED ||
            last_err == ERROR_INVALID_PARAMETER) {
            return std::unexpected(
                FileError{FileErrorCode::identity_unsupported, FileOperation::identity});
        }
        return std::unexpected(FileError{FileErrorCode::identity_failed, FileOperation::identity});
    }

    std::array<std::byte, 16> id_bytes{};
    const std::span<const unsigned char, 16> raw_id(info.FileId.Identifier);
    for (std::size_t i = 0; i < 16; ++i) {
        id_bytes[i] = static_cast<std::byte>(raw_id[i]);
    }
    return FileIdentity(FileIdentityDomain::windows_file_id_128,
                        static_cast<std::uint64_t>(info.VolumeSerialNumber), id_bytes);
#else
    struct stat st{};
    int fd = -1;
    int rc = -1;

    CX_FS_IDENTITY_UNSAFE_FFI {
        // SAFETY: fp is a live owned FILE* from an open cx::fs::File.
        // fileno and fstat query metadata synchronously without closing or
        // mutating the FILE* buffer, cursor, mode, or error indicators.
        // fd >= 0 and rc == 0 are checked before reading st.
        fd = ::fileno(fp);
        if (fd >= 0) {
            rc = ::fstat(fd, &st);
        }
    }

    if (fd < 0 || rc != 0) {
        return std::unexpected(FileError{FileErrorCode::identity_failed, FileOperation::identity});
    }
    if (!std::in_range<std::uint64_t>(st.st_dev)) {
        return std::unexpected(
            FileError{FileErrorCode::identity_unsupported, FileOperation::identity});
    }

    using InoType = decltype(st.st_ino);
    if constexpr (sizeof(InoType) > 16) {
        return std::unexpected(
            FileError{FileErrorCode::identity_unsupported, FileOperation::identity});
    }
    if constexpr (std::is_signed_v<InoType>) {
        if (st.st_ino < 0) {
            return std::unexpected(
                FileError{FileErrorCode::identity_unsupported, FileOperation::identity});
        }
    }

    std::array<std::byte, 16> id_bytes{};
    using UnsignedIno = std::make_unsigned_t<InoType>;
    auto ino_val = static_cast<UnsignedIno>(st.st_ino);
    for (std::size_t i = 0; i < sizeof(UnsignedIno); ++i) {
        id_bytes[i] = static_cast<std::byte>(ino_val & static_cast<UnsignedIno>(0xFFu));
        if constexpr (sizeof(UnsignedIno) > 1) {
            ino_val >>= 8u;
        }
    }
    return FileIdentity(FileIdentityDomain::posix_dev_ino,
                        static_cast<std::uint64_t>(st.st_dev), id_bytes);
#endif
}

} // namespace cx::fs

#undef CX_FS_IDENTITY_UNSAFE_FFI
