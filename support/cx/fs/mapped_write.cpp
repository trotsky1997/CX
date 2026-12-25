// SPDX-License-Identifier: Apache-2.0
#include "mapped_write.hpp"
#include <limits>
#include <utility>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace cx::fs {
namespace {
FileError error(FileErrorCode code, FileOperation operation) noexcept {
    return FileError{code, operation};
}
#ifdef _WIN32
std::error_code native_error() noexcept {
    return {static_cast<int>(GetLastError()), std::system_category()};
}
#else
std::error_code native_error() noexcept { return {errno, std::generic_category()}; }
#endif
} // namespace

MappedWrite::MappedWrite(MappedWrite &&o) noexcept
    : base_(std::exchange(o.base_, nullptr)),
      mapped_size_(std::exchange(o.mapped_size_, 0)),
      data_(std::exchange(o.data_, nullptr)), size_(std::exchange(o.size_, 0)) {
#ifdef _WIN32
    file_ = std::exchange(o.file_, nullptr);
    mapping_ = std::exchange(o.mapping_, nullptr);
#else
    fd_ = std::exchange(o.fd_, -1);
#endif
}

MappedWrite &MappedWrite::operator=(MappedWrite &&o) noexcept {
    if (this != &o) {
        reset();
        base_ = std::exchange(o.base_, nullptr);
        mapped_size_ = std::exchange(o.mapped_size_, 0);
        data_ = std::exchange(o.data_, nullptr);
        size_ = std::exchange(o.size_, 0);
#ifdef _WIN32
        file_ = std::exchange(o.file_, nullptr);
        mapping_ = std::exchange(o.mapping_, nullptr);
#else
        fd_ = std::exchange(o.fd_, -1);
#endif
    }
    return *this;
}

void MappedWrite::reset() noexcept {
#ifdef _WIN32
    if (base_) UnmapViewOfFile(base_);
    if (mapping_) CloseHandle(static_cast<HANDLE>(mapping_));
    if (file_) CloseHandle(static_cast<HANDLE>(file_));
    mapping_ = file_ = nullptr;
#else
    if (base_) munmap(base_, mapped_size_);
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
#endif
    base_ = nullptr;
    mapped_size_ = size_ = 0;
    data_ = nullptr;
}

Result<MappedWrite, FileError>
MappedWrite::open(const std::filesystem::path &path, std::uint64_t offset,
                  std::size_t length) noexcept {
#ifdef _WIN32
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return std::unexpected(error(FileErrorCode::open_failed, FileOperation::open_read));
    LARGE_INTEGER end{};
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileSizeEx(file, &end) || !GetFileInformationByHandle(file, &info) ||
        (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
        CloseHandle(file);
        return std::unexpected(error(FileErrorCode::open_failed, FileOperation::open_read));
    }
    if (end.QuadPart < 0 || offset > static_cast<std::uint64_t>(end.QuadPart) ||
        length > static_cast<std::uint64_t>(end.QuadPart) - offset)
        { CloseHandle(file); return std::unexpected(error(FileErrorCode::offset_out_of_range, FileOperation::open_read)); }
    MappedWrite out;
    out.file_ = file;
    out.size_ = length;
    if (!length) return out;
    SYSTEM_INFO si{}; GetSystemInfo(&si);
    const std::uint64_t gran = si.dwAllocationGranularity;
    const std::uint64_t aligned = offset - offset % gran;
    const std::uint64_t delta = offset - aligned;
    if (length > std::numeric_limits<std::size_t>::max() - delta) {
        out.reset(); return std::unexpected(error(FileErrorCode::offset_out_of_range, FileOperation::open_read));
    }
    out.mapped_size_ = static_cast<std::size_t>(delta) + length;
    HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READWRITE, 0, 0, nullptr);
    if (!mapping) { out.reset(); return std::unexpected(error(FileErrorCode::open_failed, FileOperation::open_read)); }
    out.mapping_ = mapping;
    out.base_ = MapViewOfFile(mapping, FILE_MAP_WRITE, static_cast<DWORD>(aligned >> 32),
                              static_cast<DWORD>(aligned), out.mapped_size_);
    if (!out.base_) { out.reset(); return std::unexpected(error(FileErrorCode::open_failed, FileOperation::open_read)); }
    out.data_ = static_cast<std::byte *>(out.base_) + delta;
#else
    int fd = ::open(path.c_str(), O_RDWR);
    if (fd < 0) return std::unexpected(error(FileErrorCode::open_failed, FileOperation::open_read));
    struct stat st{};
    if (fstat(fd, &st) || !S_ISREG(st.st_mode)) {
        ::close(fd); return std::unexpected(error(FileErrorCode::open_failed, FileOperation::open_read));
    }
    if (st.st_size < 0 || offset > static_cast<std::uint64_t>(st.st_size) ||
        length > static_cast<std::uint64_t>(st.st_size) - offset) {
        ::close(fd); return std::unexpected(error(FileErrorCode::offset_out_of_range, FileOperation::open_read));
    }
    MappedWrite out;
    out.fd_ = fd;
    out.size_ = length;
    if (!length) return out;
    const long page = sysconf(_SC_PAGE_SIZE);
    if (page <= 0) { out.reset(); return std::unexpected(error(FileErrorCode::open_failed, FileOperation::open_read)); }
    const std::uint64_t aligned = offset - offset % static_cast<std::uint64_t>(page);
    const std::uint64_t delta = offset - aligned;
    if (length > std::numeric_limits<std::size_t>::max() - delta ||
        aligned > static_cast<std::uint64_t>(std::numeric_limits<off_t>::max())) {
        out.reset(); return std::unexpected(error(FileErrorCode::offset_out_of_range, FileOperation::open_read));
    }
    out.mapped_size_ = static_cast<std::size_t>(delta) + length;
    out.base_ = mmap(nullptr, out.mapped_size_, PROT_READ | PROT_WRITE, MAP_SHARED,
                     fd, static_cast<off_t>(aligned));
    if (out.base_ == MAP_FAILED) {
        out.base_ = nullptr; out.reset();
        return std::unexpected(error(FileErrorCode::open_failed, FileOperation::open_read));
    }
    out.data_ = static_cast<std::byte *>(out.base_) + delta;
#endif
    return out;
}

Result<void, FileError> MappedWrite::flush() & noexcept {
    // A zero-length mapping can still own an open file. Distinguish it
    // from default-constructed, moved-from and explicitly closed owners.
#ifdef _WIN32
    if (!file_)
#else
    if (fd_ < 0)
#endif
        return std::unexpected(error(FileErrorCode::closed, FileOperation::flush));
    if (!size_) return {};
#ifdef _WIN32
    if (!FlushViewOfFile(base_, mapped_size_))
#else
    if (msync(base_, mapped_size_, MS_SYNC) != 0)
#endif
        return std::unexpected(error(FileErrorCode::flush_failed, FileOperation::flush));
    return {};
}

Result<void, FileError> MappedWrite::close() & noexcept {
    if (!base_ && !size_ &&
#ifdef _WIN32
        !file_ && !mapping_
#else
        fd_ < 0
#endif
    ) return std::unexpected(error(FileErrorCode::closed, FileOperation::close));
    bool failed = false;
#ifdef _WIN32
    if (base_ && !UnmapViewOfFile(base_)) failed = true;
    if (mapping_ && !CloseHandle(static_cast<HANDLE>(mapping_))) failed = true;
    if (file_ && !CloseHandle(static_cast<HANDLE>(file_))) failed = true;
    base_ = mapping_ = file_ = nullptr;
#else
    if (base_ && munmap(base_, mapped_size_) != 0) failed = true;
    if (fd_ >= 0 && ::close(fd_) != 0) failed = true;
    base_ = nullptr; fd_ = -1;
#endif
    data_ = nullptr; size_ = mapped_size_ = 0;
    if (failed) return std::unexpected(error(FileErrorCode::close_failed, FileOperation::close));
    return {};
}

} // namespace cx::fs
