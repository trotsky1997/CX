// SPDX-License-Identifier: Apache-2.0
// Out-of-line explicit-offset File reads; platform declarations stay private.
#ifndef CX_FS_RANDOM_HEADERS_INCLUDED
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <expected>
#include <limits>
#include <type_traits>
#ifndef _WIN32
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#else
#include <utility>
#endif
#endif

#if defined(__has_cpp_attribute) && __has_cpp_attribute(cx::unsafe)
#define CX_FS_RANDOM_UNSAFE_FFI [[cx::unsafe("ffi")]]
#else
#define CX_FS_RANDOM_UNSAFE_FFI
#endif

namespace cx::fs {

Result<io::Read, FileError> File::read_at(std::uint64_t offset,
                                          MutableBytes destination) & {
    constexpr auto op = FileOperation::read_at;
    if (!handle_ || mode_ == FileMode::closed)
        return std::unexpected(FileError{FileErrorCode::closed, op});
    if (mode_ != FileMode::read)
        return std::unexpected(FileError{FileErrorCode::wrong_mode, op});
    if (latched_error_)
        return std::unexpected(FileError{*latched_error_, op});
    if (destination.empty())
        return io::Read{0, false};

#ifdef _WIN32
    if (!std::in_range<long long>(offset))
        return std::unexpected(FileError{FileErrorCode::offset_out_of_range, op});
    auto current = stdio_position(handle_.get(), op);
    if (!current)
        return std::unexpected(current.error());
    auto moved = stdio_seek(handle_.get(), static_cast<std::int64_t>(offset), SeekOrigin::begin);
    if (!moved)
        return std::unexpected(moved.error());
    std::size_t got = 0;
    bool err = false, eof = false;
    CX_FS_RANDOM_UNSAFE_FFI {
        // SAFETY: the owned read-mode FILE and destination are live for this
        // synchronous fread; only its confirmed count and indicators escape.
        got = std::fread(destination.data(), 1, destination.size(), handle_.get());
        err = std::ferror(handle_.get()) != 0;
        eof = std::feof(handle_.get()) != 0;
    }
    auto restored = stdio_seek(handle_.get(), static_cast<std::int64_t>(*current), SeekOrigin::begin);
    if (!restored) {
        latched_error_ = FileErrorCode::read_at_failed;
        return std::unexpected(FileError{FileErrorCode::read_at_failed, op});
    }
    if (err) {
        latched_error_ = FileErrorCode::read_at_failed;
        if (got == 0) return std::unexpected(FileError{FileErrorCode::read_at_failed, op});
        return io::Read{got, false};
    }
    return io::Read{got, eof};
#else
    if (!std::in_range<off_t>(offset))
        return std::unexpected(FileError{FileErrorCode::offset_out_of_range, op});
    const int fd = ::fileno(handle_.get());
    struct stat info{};
    int stat_rc = -1;
    CX_FS_RANDOM_UNSAFE_FFI {
        // SAFETY: fileno borrows the owned FILE and fstat writes to a local
        // object; the descriptor never escapes this method.
        stat_rc = ::fstat(fd, &info);
    }
    if (stat_rc != 0 || !S_ISREG(info.st_mode))
        return std::unexpected(FileError{FileErrorCode::read_at_failed, op});
    const std::size_t request = std::min(destination.size(),
        static_cast<std::size_t>(std::numeric_limits<ssize_t>::max()));
    ssize_t got = -1;
    CX_FS_RANDOM_UNSAFE_FFI {
        // SAFETY: fd belongs to the open read FILE, offset is representable,
        // and destination has request writable bytes. pread does not alter
        // the shared file description offset or stdio buffering.
        got = ::pread(fd, destination.data(), request, static_cast<off_t>(offset));
    }
    if (got < 0) {
        latched_error_ = FileErrorCode::read_at_failed;
        return std::unexpected(FileError{FileErrorCode::read_at_failed, op});
    }
    return io::Read{static_cast<std::size_t>(got),
                    static_cast<std::size_t>(got) < request};
#endif
}

} // namespace cx::fs
#undef CX_FS_RANDOM_UNSAFE_FFI
