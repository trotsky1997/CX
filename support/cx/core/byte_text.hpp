#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "byte_buffer.hpp"

namespace cx {

// Encoding-neutral, owning, explicitly length-bearing text bytes.
// Embedded NUL and any octet are preserved. This is NOT validated UTF-8,
// nor a C-string; UTF-8 validation/decoding is a distinct checked API.
class ByteText {
    ByteBuffer bytes_;

public:
    constexpr ByteText() noexcept = default;
    constexpr explicit ByteText(const ByteBuffer& source) noexcept : bytes_(source) {}

    [[nodiscard]] constexpr int byte_size() const noexcept { return bytes_.size(); }
    [[nodiscard]] constexpr int capacity() const noexcept { return bytes_.capacity(); }
    [[nodiscard]] constexpr bool empty() const noexcept { return bytes_.empty(); }
    [[nodiscard]] constexpr bool full() const noexcept { return bytes_.full(); }

    [[nodiscard]] constexpr bool try_set_capacity(int n) noexcept {
        return bytes_.try_set_capacity(n);
    }
    [[nodiscard]] constexpr bool try_append_byte(unsigned int byte) noexcept {
        return bytes_.try_append(byte);
    }
    [[nodiscard]] constexpr bool try_append_bytes(const ByteBuffer& source) noexcept {
        return bytes_.try_append_bytes(source);
    }
    [[nodiscard]] constexpr bool try_append_text(const ByteText& source) noexcept {
        return bytes_.try_append_bytes(source.bytes_);
    }
    [[nodiscard]] constexpr bool try_replace(const ByteBuffer& source) noexcept {
        return bytes_.try_replace(source);
    }
    [[nodiscard]] constexpr bool try_read(int index, unsigned int& out) const noexcept {
        return bytes_.try_read(index, out);
    }
    [[nodiscard]] constexpr ScalarResult try_at(int index) const noexcept {
        return bytes_.try_at(index);
    }
    [[nodiscard]] constexpr ScalarResult try_next(int& offset) const noexcept {
        return bytes_.try_next(offset);
    }
    [[nodiscard]] constexpr bool try_truncate(int length) noexcept {
        return bytes_.try_truncate(length);
    }
    constexpr void clear() noexcept { bytes_.clear(); }
};

} // namespace cx
