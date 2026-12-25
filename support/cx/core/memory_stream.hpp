#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "stream.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string_view>

namespace cx::io {

enum class MemoryStreamError : std::uint8_t {
    no_space,
    out_of_range,
};

[[nodiscard]] constexpr std::string_view error_code(MemoryStreamError err) noexcept {
    switch (err) {
    case MemoryStreamError::no_space:
        return "cx.io.no_space";
    case MemoryStreamError::out_of_range:
        return "cx.io.out_of_range";
    }
    return "cx.io.unknown";
}

namespace detail {

// Overlap-safe byte copy between equal-sized spans without raw pointer
// arithmetic or C raw-memory calls. Uses ISO C++ std::less<const void *>
// total ordering over pointer values to choose forward vs backward copy.
inline void copy_bytes_overlap_safe(MutableBytes destination, Bytes source) noexcept {
    const std::size_t count = destination.size();
    if (count == 0)
        return;
    const void *const dst_addr = destination.data();
    const void *const src_addr = source.data();
    if (dst_addr == src_addr)
        return;
    if (std::less<const void *>{}(dst_addr, src_addr)) {
        for (std::size_t i = 0; i < count; ++i)
            destination[i] = source[i];
    } else {
        for (std::size_t i = count; i > 0; --i)
            destination[i - std::size_t{1}] = source[i - std::size_t{1}];
    }
}

} // namespace detail

// Synchronous borrowed in-memory reader over cx::Bytes.
// Does not own or allocate storage; the caller must keep the backing buffer
// alive and unmodified while the reader borrows it. Not thread-safe without
// external synchronization.
class SpanReader {
    Bytes source_;
    std::size_t position_;

  public:
    SpanReader() = delete;

    explicit constexpr SpanReader(Bytes source) noexcept : source_(source), position_(0) {}

    [[nodiscard]] constexpr std::size_t position() const noexcept { return position_; }

    [[nodiscard]] constexpr std::size_t remaining() const noexcept {
        return source_.size() - position_;
    }

    // Set the absolute position within the existing span, including its end.
    // Invalid seeks leave the cursor and storage unchanged.
    [[nodiscard]] constexpr Result<void, MemoryStreamError>
    seek(std::size_t offset) noexcept {
        if (offset > source_.size())
            return std::unexpected(MemoryStreamError::out_of_range);
        position_ = offset;
        return {};
    }

    // Copies at most min(destination.size(), remaining()) bytes and advances
    // position() by the copied count.
    // - Zero-length requests return Read{0, false} without inferring EOF or
    //   moving the cursor.
    // - Nonzero requests set eof=true when consuming the final bytes or when
    //   remaining() is already 0.
    [[nodiscard]] Result<Read, MemoryStreamError> read_some(MutableBytes destination) noexcept {
        if (destination.empty())
            return Read{0, false};
        const std::size_t avail = remaining();
        if (avail == 0)
            return Read{0, true};
        const std::size_t count = destination.size() < avail ? destination.size() : avail;
        detail::copy_bytes_overlap_safe(destination.subspan(0, count),
                                        source_.subspan(position_, count));
        position_ += count;
        return Read{count, position_ == source_.size()};
    }
};

// Synchronous borrowed in-memory writer over cx::MutableBytes.
// Does not own or allocate storage; the caller must keep the backing buffer
// alive and free of unsynchronized external aliasing while the writer borrows
// it. Not thread-safe without external synchronization.
class SpanWriter {
    MutableBytes destination_;
    std::size_t position_;

  public:
    SpanWriter() = delete;

    explicit constexpr SpanWriter(MutableBytes destination) noexcept
        : destination_(destination), position_(0) {}

    [[nodiscard]] constexpr std::size_t position() const noexcept { return position_; }

    [[nodiscard]] constexpr std::size_t remaining() const noexcept {
        return destination_.size() - position_;
    }

    // Set the absolute position within the existing span, including its end.
    // Invalid seeks leave the cursor and storage unchanged.
    [[nodiscard]] constexpr Result<void, MemoryStreamError>
    seek(std::size_t offset) noexcept {
        if (offset > destination_.size())
            return std::unexpected(MemoryStreamError::out_of_range);
        position_ = offset;
        return {};
    }

    // Writes at most min(source.size(), remaining()) bytes and advances
    // position() by the written count.
    // - Zero-length writes succeed with 0 without touching memory, even when
    //   remaining() == 0.
    // - Nonzero writes when remaining() == 0 fail with
    //   MemoryStreamError::no_space and zero new progress.
    [[nodiscard]] Result<std::size_t, MemoryStreamError> write_some(Bytes source) noexcept {
        if (source.empty())
            return std::size_t{0};
        const std::size_t avail = remaining();
        if (avail == 0)
            return std::unexpected(MemoryStreamError::no_space);
        const std::size_t count = source.size() < avail ? source.size() : avail;
        detail::copy_bytes_overlap_safe(destination_.subspan(position_, count),
                                        source.subspan(0, count));
        position_ += count;
        return count;
    }
};

} // namespace cx::io
