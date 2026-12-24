// SPDX-License-Identifier: Apache-2.0
#include "mapped_file.hpp"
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
std::error_code last_error() noexcept {
#ifdef _WIN32
    return {static_cast<int>(GetLastError()), std::system_category()};
#else
    return {errno, std::generic_category()};
#endif
}
}

MappedFile::MappedFile(MappedFile &&other) noexcept
    : data_(std::exchange(other.data_, nullptr)),
      size_(std::exchange(other.size_, 0)) {
#ifdef _WIN32
    file_ = std::exchange(other.file_, nullptr);
    mapping_ = std::exchange(other.mapping_, nullptr);
#else
    fd_ = std::exchange(other.fd_, -1);
#endif
}

MappedFile &MappedFile::operator=(MappedFile &&other) noexcept {
    if (this != &other) {
        reset();
        data_ = std::exchange(other.data_, nullptr);
        size_ = std::exchange(other.size_, 0);
#ifdef _WIN32
        file_ = std::exchange(other.file_, nullptr);
        mapping_ = std::exchange(other.mapping_, nullptr);
#else
        fd_ = std::exchange(other.fd_, -1);
#endif
    }
    return *this;
}

void MappedFile::reset() noexcept {
#ifdef _WIN32
    if (data_) UnmapViewOfFile(data_);
    if (mapping_) CloseHandle(static_cast<HANDLE>(mapping_));
    if (file_) CloseHandle(static_cast<HANDLE>(file_));
    file_ = mapping_ = nullptr;
#else
    if (data_) munmap(data_, size_);
    if (fd_ >= 0) close(fd_);
    fd_ = -1;
#endif
    data_ = nullptr;
    size_ = 0;
}

std::expected<MappedFile, std::error_code>
MappedFile::open(const std::filesystem::path &path, std::size_t max_size) noexcept {
#ifdef _WIN32
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return std::unexpected(last_error());
    LARGE_INTEGER length{};
    if (!GetFileSizeEx(file, &length)) {
        auto error = last_error(); CloseHandle(file); return std::unexpected(error);
    }
    if (length.QuadPart < 0 || static_cast<unsigned long long>(length.QuadPart) > max_size ||
        static_cast<unsigned long long>(length.QuadPart) > std::numeric_limits<std::size_t>::max()) {
        CloseHandle(file); return std::unexpected(std::make_error_code(std::errc::file_too_large));
    }
    MappedFile result;
    result.file_ = file;
    result.size_ = static_cast<std::size_t>(length.QuadPart);
    if (result.size_ == 0) return result;
    HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
    if (!mapping) { auto error = last_error(); result.reset(); return std::unexpected(error); }
    result.mapping_ = mapping;
    result.data_ = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
    if (!result.data_) { auto error = last_error(); result.reset(); return std::unexpected(error); }
    return result;
#else
    int fd = ::open(path.c_str(), O_RDONLY);
    if (fd < 0) return std::unexpected(last_error());
    struct stat info{};
    if (fstat(fd, &info) != 0) { auto error = last_error(); close(fd); return std::unexpected(error); }
    if (info.st_size < 0 || static_cast<unsigned long long>(info.st_size) > max_size ||
        static_cast<unsigned long long>(info.st_size) > std::numeric_limits<std::size_t>::max()) {
        close(fd); return std::unexpected(std::make_error_code(std::errc::file_too_large));
    }
    MappedFile result;
    result.fd_ = fd;
    result.size_ = static_cast<std::size_t>(info.st_size);
    if (result.size_ == 0) return result;
    result.data_ = mmap(nullptr, result.size_, PROT_READ, MAP_PRIVATE, fd, 0);
    if (result.data_ == MAP_FAILED) {
        auto error = last_error(); result.data_ = nullptr; result.reset(); return std::unexpected(error);
    }
    return result;
#endif
}

} // namespace cx::fs
