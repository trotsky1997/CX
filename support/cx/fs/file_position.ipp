// SPDX-License-Identifier: Apache-2.0
// Out-of-line native File cursor implementation.
// Included by support/cx/fs/file_position.cpp (and future cx.fs module
// implementation wrappers) so platform declarations never leak into
// consumers of support/cx/fs/file.hpp.

#ifndef CX_FS_POSITION_HEADERS_INCLUDED
#include <cstdint>
#include <cstdio>
#include <expected>
#include <utility>

#ifndef _WIN32
#include <sys/types.h>
#endif
#endif

#if defined(__has_cpp_attribute)
#if __has_cpp_attribute(cx::unsafe)
#define CX_FS_POSITION_UNSAFE_FFI [[cx::unsafe("ffi")]]
#else
#define CX_FS_POSITION_UNSAFE_FFI
#endif
#else
#define CX_FS_POSITION_UNSAFE_FFI
#endif

namespace cx::fs {

Result<std::uint64_t, FileError> File::stdio_position(std::FILE *fp,
                                                       FileOperation operation) noexcept {
#ifdef _WIN32
    long long native_position = -1;
    CX_FS_POSITION_UNSAFE_FFI {
        // SAFETY: fp is a live FILE* owned by an open cx::fs::File. The CRT
        // query borrows the stream synchronously and writes only its scalar
        // return value; it does not transfer or expose the handle.
        native_position = ::_ftelli64(fp);
    }
#else
    off_t native_position = -1;
    CX_FS_POSITION_UNSAFE_FFI {
        // SAFETY: fp is a live FILE* owned by an open cx::fs::File. The POSIX
        // query borrows the stream synchronously and writes only its scalar
        // return value; it does not transfer or expose the handle.
        native_position = ::ftello(fp);
    }
#endif

    if (std::cmp_less(native_position, 0)) {
        return std::unexpected(FileError{FileErrorCode::position_failed, operation});
    }
    if (!std::in_range<std::uint64_t>(native_position)) {
        return std::unexpected(FileError{FileErrorCode::offset_out_of_range, operation});
    }
    return static_cast<std::uint64_t>(native_position);
}

Result<void, FileError> File::stdio_seek(std::FILE *fp, std::int64_t offset,
                                         SeekOrigin origin) noexcept {
    int whence = 0;
    switch (origin) {
    case SeekOrigin::begin:
        whence = SEEK_SET;
        break;
    case SeekOrigin::current:
        whence = SEEK_CUR;
        break;
    case SeekOrigin::end:
        whence = SEEK_END;
        break;
    default:
        return std::unexpected(FileError{FileErrorCode::invalid_seek_origin,
                                         FileOperation::seek});
    }

#ifdef _WIN32
    if (!std::in_range<long long>(offset)) {
        return std::unexpected(
            FileError{FileErrorCode::offset_out_of_range, FileOperation::seek});
    }
    const long long native_offset = static_cast<long long>(offset);
    int rc = -1;
    CX_FS_POSITION_UNSAFE_FFI {
        // SAFETY: fp is a live FILE* owned by an open cx::fs::File, offset is
        // representable by the UCRT's signed 64-bit offset parameter, and
        // whence is one of SEEK_SET/SEEK_CUR/SEEK_END. The call borrows fp and
        // does not transfer or expose the handle.
        rc = ::_fseeki64(fp, native_offset, whence);
    }
#else
    if (!std::in_range<off_t>(offset)) {
        return std::unexpected(
            FileError{FileErrorCode::offset_out_of_range, FileOperation::seek});
    }
    const off_t native_offset = static_cast<off_t>(offset);
    int rc = -1;
    CX_FS_POSITION_UNSAFE_FFI {
        // SAFETY: fp is a live FILE* owned by an open cx::fs::File, offset is
        // representable by POSIX off_t, and whence is one of
        // SEEK_SET/SEEK_CUR/SEEK_END. The call borrows fp and does not transfer
        // or expose the handle.
        rc = ::fseeko(fp, native_offset, whence);
    }
#endif

    if (rc != 0) {
        return std::unexpected(FileError{FileErrorCode::seek_failed, FileOperation::seek});
    }
    return {};
}

Result<std::uint64_t, FileError> File::position() const & {
    if (!handle_ || mode_ == FileMode::closed) {
        return std::unexpected(FileError{FileErrorCode::closed, FileOperation::position});
    }
    if (latched_error_) {
        return std::unexpected(FileError{*latched_error_, FileOperation::position});
    }
    return stdio_position(handle_.get(), FileOperation::position);
}

Result<std::uint64_t, FileError> File::seek(std::int64_t offset, SeekOrigin origin) & {
    if (!handle_ || mode_ == FileMode::closed) {
        return std::unexpected(FileError{FileErrorCode::closed, FileOperation::seek});
    }
    if (latched_error_) {
        return std::unexpected(FileError{*latched_error_, FileOperation::seek});
    }

    switch (origin) {
    case SeekOrigin::begin:
    case SeekOrigin::current:
    case SeekOrigin::end:
        break;
    default:
        return std::unexpected(
            FileError{FileErrorCode::invalid_seek_origin, FileOperation::seek});
    }

    auto seek_result = stdio_seek(handle_.get(), offset, origin);
    if (!seek_result) {
        return std::unexpected(seek_result.error());
    }

    // The native seek succeeded and cleared stdio's EOF indicator. Mirror that
    // successful transition even if the follow-up position query fails.
    eof_reached_ = false;
    return stdio_position(handle_.get(), FileOperation::seek);
}

} // namespace cx::fs

#undef CX_FS_POSITION_UNSAFE_FFI
