#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_FS_BUILDING_MODULE
#include "file.hpp"
#endif

namespace cx::fs {

// Writable mapping of a region in an existing local regular file. bytes() is
// borrowed and remains valid only while this owner remains unmoved and open.
// flush() makes mapping changes visible through the operating system mapping
// interface; it does not promise durable storage.
class MappedWrite {
    void *base_ = nullptr;
    std::size_t mapped_size_ = 0;
    std::byte *data_ = nullptr;
    std::size_t size_ = 0;
#ifdef _WIN32
    void *file_ = nullptr;
    void *mapping_ = nullptr;
#else
    int fd_ = -1;
#endif

    void reset() noexcept;

  public:
    MappedWrite() noexcept = default;
    ~MappedWrite() noexcept { reset(); }
    MappedWrite(const MappedWrite &) = delete;
    MappedWrite &operator=(const MappedWrite &) = delete;
    MappedWrite(MappedWrite &&other) noexcept;
    MappedWrite &operator=(MappedWrite &&other) noexcept;

    // Maps [offset, offset + length) of an existing regular file. Empty
    // regions are valid when offset is at most the current file size.
    [[nodiscard]] static Result<MappedWrite, FileError>
    open(const std::filesystem::path &path, std::uint64_t offset,
         std::size_t length) noexcept;

    [[nodiscard]] MutableBytes bytes() & noexcept { return {data_, size_}; }
    MutableBytes bytes() && = delete;
    MutableBytes bytes() const && = delete;
    [[nodiscard]] std::size_t size() const noexcept { return size_; }
    [[nodiscard]] bool empty() const noexcept { return size_ == 0; }

    // Flushes this region through the OS mapping API, then closes the mapping
    // and owned file handle. Cleanup is completed even if an operation fails.
    [[nodiscard]] Result<void, FileError> flush() & noexcept;
    void flush() && = delete;
    void flush() const && = delete;
    [[nodiscard]] Result<void, FileError> close() & noexcept;
    void close() && = delete;
    void close() const && = delete;
};

} // namespace cx::fs
