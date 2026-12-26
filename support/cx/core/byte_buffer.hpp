#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "byte_storage.hpp"
#include "scalar_result.hpp"

namespace cx {

// Fixed owning byte storage with length and configurable logical capacity.
// All bytes are exactly 0..255; no borrowed pointer/terminator contract.
class ByteBuffer {
    ByteStorage bytes_{};
    int size_ = 0;
    int capacity_ = static_cast<int>(sizeof(ByteStorage) / sizeof(unsigned char));

public:
    [[nodiscard]] static constexpr int maximum_capacity() noexcept {
        return static_cast<int>(sizeof(ByteStorage) / sizeof(unsigned char));
    }
    [[nodiscard]] constexpr int size() const noexcept { return size_; }
    [[nodiscard]] constexpr int capacity() const noexcept { return capacity_; }
    [[nodiscard]] constexpr bool empty() const noexcept { return size_ == 0; }
    [[nodiscard]] constexpr bool full() const noexcept { return size_ == capacity_; }

    [[nodiscard]] constexpr bool try_set_capacity(int n) noexcept {
        if (size_ != 0 || n < 0 || n > maximum_capacity()) return false;
        capacity_ = n;
        return true;
    }

    [[nodiscard]] constexpr bool try_append(unsigned int byte) noexcept {
        if (byte > 255u || size_ == capacity_) return false;
        bytes_[size_] = static_cast<unsigned char>(byte);
        ++size_;
        return true;
    }

    // Preflight the full source length, then copy only selected bytes.
    // The captured length makes self-append safe; no source byte overlaps
    // the new destination interval. Failure never partially appends.
    [[nodiscard]] constexpr bool try_append_bytes(const ByteBuffer& source) noexcept {
        const int count = source.size_;
        if (count > capacity_ - size_) return false;
        const int start = size_;
        for (int i = 0; i < count; ++i)
            bytes_[start + i] = source.bytes_[i];
        size_ = start + count;
        return true;
    }

    // Destination capacity is retained. Self-replacement is valid.
    [[nodiscard]] constexpr bool try_replace(const ByteBuffer& source) noexcept {
        const int count = source.size_;
        if (count > capacity_) return false;
        for (int i = 0; i < count; ++i)
            bytes_[i] = source.bytes_[i];
        size_ = count;
        return true;
    }

    [[nodiscard]] constexpr bool try_read(int index, unsigned int& out) const noexcept {
        if (index < 0 || index >= size_) return false;
        out = bytes_[index];
        return true;
    }

    [[nodiscard]] constexpr bool try_set(int index, unsigned int byte) noexcept {
        if (index < 0 || index >= size_ || byte > 255u) return false;
        bytes_[index] = static_cast<unsigned char>(byte);
        return true;
    }

    [[nodiscard]] constexpr ScalarResult try_at(int index) const noexcept {
        unsigned int out = 0;
        if (!try_read(index, out))
            return ScalarResult(ScalarUnexpected{ScalarError::out_of_range});
        return ScalarResult(static_cast<int>(out));
    }

    // Caller retains the cursor as a scalar index, not a borrowed address.
    // A failed read does not advance it.
    [[nodiscard]] constexpr ScalarResult try_next(int& offset) const noexcept {
        unsigned int out = 0;
        if (!try_read(offset, out))
            return ScalarResult(ScalarUnexpected{ScalarError::out_of_range});
        ++offset;
        return ScalarResult(static_cast<int>(out));
    }

    [[nodiscard]] constexpr bool try_truncate(int length) noexcept {
        if (length < 0 || length > size_) return false;
        size_ = length;
        return true;
    }

    constexpr void clear() noexcept { size_ = 0; }
};

} // namespace cx
