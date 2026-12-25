#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_FS_BUILDING_MODULE
#include <cx/fs/file.hpp>
#include <algorithm>
#include <cstdint>
#include <limits>
#include <utility>
#endif

namespace cx::fs {

enum class RegionErrorCode : std::uint8_t { closed, wrong_mode, overflow, outside_region, early_eof, file_error };

class RegionError {
    RegionErrorCode kind_;
    std::optional<FileError> file_error_{};
    std::uint64_t confirmed_ = 0;
  public:
    constexpr explicit RegionError(RegionErrorCode kind) noexcept : kind_(kind) {}
    constexpr explicit RegionError(FileError error) noexcept
        : kind_(RegionErrorCode::file_error), file_error_(error) {}
    constexpr RegionError(RegionErrorCode kind, std::uint64_t confirmed) noexcept
        : kind_(kind), confirmed_(confirmed) {}
    [[nodiscard]] constexpr RegionErrorCode kind() const noexcept { return kind_; }
    [[nodiscard]] constexpr const std::optional<FileError>& file_error() const noexcept { return file_error_; }
    [[nodiscard]] constexpr std::uint64_t confirmed_bytes() const noexcept { return confirmed_; }
};

// Owned bounded view over an ordinary seekable file. The range is not a
// snapshot; external writes or truncation can change subsequent reads.
class FileRegion {
    File file_;
    std::uint64_t offset_;
    std::uint64_t length_;
    std::uint64_t position_ = 0;
    FileRegion(File&& file, std::uint64_t offset, std::uint64_t length) noexcept
        : file_(std::move(file)), offset_(offset), length_(length) {}
    friend Result<FileRegion, RegionError> region(File&&, std::uint64_t, std::uint64_t);
  public:
    FileRegion(const FileRegion&) = delete;
    FileRegion& operator=(const FileRegion&) = delete;
    FileRegion(FileRegion&&) noexcept = default;
    FileRegion& operator=(FileRegion&&) noexcept = default;
    [[nodiscard]] constexpr std::uint64_t length() const noexcept { return length_; }
    [[nodiscard]] constexpr std::uint64_t position() const noexcept { return position_; }
    [[nodiscard]] constexpr std::uint64_t remaining() const noexcept { return length_ - position_; }
    [[nodiscard]] Result<io::Read, RegionError> read_some(MutableBytes destination) & {
        // A closed region (including a moved-from one) cannot report a
        // successful empty read or EOF merely because its range is exhausted.
        if (!file_.is_open())
            return std::unexpected(RegionError{FileError{FileErrorCode::closed, FileOperation::read_at}});
        if (destination.empty()) return io::Read{0, false};
        if (position_ == length_) return io::Read{0, true};
        const auto take64 = std::min<std::uint64_t>(remaining(), destination.size());
        auto got = file_.read_at(offset_ + position_, destination.first(static_cast<std::size_t>(take64)));
        if (!got) return std::unexpected(RegionError{got.error()});
        if (got->count > take64) return std::unexpected(RegionError{RegionErrorCode::file_error});
        position_ += got->count;
        if (got->eof && position_ < length_)
            return std::unexpected(RegionError{RegionErrorCode::early_eof, got->count});
        return io::Read{got->count, position_ == length_};
    }
    void read_some(MutableBytes) && = delete;
    [[nodiscard]] Result<void, RegionError> close() & {
        auto result = file_.close();
        if (!result) return std::unexpected(RegionError{result.error()});
        return {};
    }
};

[[nodiscard]] inline Result<FileRegion, RegionError>
region(File&& file, std::uint64_t offset, std::uint64_t length) {
    if (!file.is_open()) return std::unexpected(RegionError{RegionErrorCode::closed});
    // Factory can inspect mode through a zero-sized read_at only, but must
    // not consume the File on failure. File::read_at validates mode first.
    if (offset > std::numeric_limits<std::uint64_t>::max() - length)
        return std::unexpected(RegionError{RegionErrorCode::overflow});
    // Use a zero-byte probe only after binding to lvalue; it validates read mode
    // and any latched error without changing cursor or consuming bytes.
    auto probe = file.read_at(offset, MutableBytes{});
    if (!probe) return std::unexpected(RegionError{probe.error()});
    return FileRegion{std::move(file), offset, length};
}

} // namespace cx::fs
