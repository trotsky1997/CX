#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_FS_BUILDING_MODULE
#include "../core/text.hpp"
#endif
#include <cstddef>
#include <expected>
#include <filesystem>
#include <system_error>

namespace cx::fs {

// Read-only mapping of one explicitly supplied local file. Any Bytes returned by
// bytes() is borrowed and remains valid only while this owner remains unmoved
// and alive. The owner never modifies the file.
class MappedFile {
    void *data_ = nullptr;
    std::size_t size_ = 0;
#ifdef _WIN32
    void *file_ = nullptr;
    void *mapping_ = nullptr;
#else
    int fd_ = -1;
#endif

    void reset() noexcept;

  public:
    MappedFile() noexcept = default;
    ~MappedFile() noexcept { reset(); }
    MappedFile(const MappedFile &) = delete;
    MappedFile &operator=(const MappedFile &) = delete;
    MappedFile(MappedFile &&other) noexcept;
    MappedFile &operator=(MappedFile &&other) noexcept;

    [[nodiscard]] static std::expected<MappedFile, std::error_code>
    open(const std::filesystem::path &path,
         std::size_t max_size = static_cast<std::size_t>(-1)) noexcept;

    [[nodiscard]] Bytes bytes() const & noexcept {
        return {static_cast<const std::byte *>(data_), size_};
    }
    Bytes bytes() const && = delete;
    [[nodiscard]] std::size_t size() const noexcept { return size_; }
    [[nodiscard]] bool empty() const noexcept { return size_ == 0; }
};

} // namespace cx::fs
