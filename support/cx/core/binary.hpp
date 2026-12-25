#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_CORE_BUILDING_MODULE
#include "text.hpp"
#endif

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string_view>

namespace cx {

enum class BinaryErrorKind : std::uint8_t { insufficient_bytes, invalid_varint, overflow, payload_limit };

class BinaryError {
    BinaryErrorKind kind_;
    std::size_t byte_offset_;
  public:
    constexpr BinaryError() = delete;
    constexpr BinaryError(BinaryErrorKind kind, std::size_t offset) noexcept
        : kind_(kind), byte_offset_(offset) {}
    [[nodiscard]] constexpr BinaryErrorKind kind() const noexcept { return kind_; }
    [[nodiscard]] constexpr std::size_t byte_offset() const noexcept { return byte_offset_; }
    [[nodiscard]] constexpr std::string_view code() const noexcept {
        switch (kind_) {
        case BinaryErrorKind::insufficient_bytes: return "cx.core.binary.insufficient_bytes";
        case BinaryErrorKind::invalid_varint: return "cx.core.binary.invalid_varint";
        case BinaryErrorKind::overflow: return "cx.core.binary.overflow";
        case BinaryErrorKind::payload_limit: return "cx.core.binary.payload_limit";
        }
        return "cx.core.binary.unknown";
    }
    constexpr bool operator==(const BinaryError &) const noexcept = default;
};

class BinaryReader {
    Bytes input_;
    std::size_t position_ = 0;
    template <std::size_t N, bool Little>
    [[nodiscard]] Result<std::uint64_t, BinaryError> read_integer() noexcept {
        if (N > input_.size() - position_)
            return std::unexpected(BinaryError(BinaryErrorKind::insufficient_bytes, position_));
        std::uint64_t value = 0;
        for (std::size_t i = 0; i < N; ++i) {
            const std::size_t shift_index = Little ? i : (N - 1 - i);
            value |= static_cast<std::uint64_t>(std::to_integer<unsigned char>(input_[position_ + i]))
                     << (shift_index * 8);
        }
        position_ += N;
        return value;
    }
  public:
    explicit constexpr BinaryReader(Bytes input) noexcept : input_(input) {}
    [[nodiscard]] constexpr std::size_t position() const noexcept { return position_; }
    [[nodiscard]] constexpr std::size_t remaining() const noexcept { return input_.size() - position_; }
    [[nodiscard]] Bytes remainder() & noexcept { return input_.subspan(position_); }
    [[nodiscard]] Bytes consumed() & noexcept { return input_.first(position_); }
    Bytes remainder() && = delete;
    Bytes consumed() && = delete;
    [[nodiscard]] Result<std::uint8_t, BinaryError> read_u8() noexcept {
        auto v = read_integer<1, true>(); if (!v) return std::unexpected(v.error()); return static_cast<std::uint8_t>(*v);
    }
    [[nodiscard]] Result<std::uint16_t, BinaryError> read_u16_le() noexcept {
        auto v = read_integer<2, true>(); if (!v) return std::unexpected(v.error()); return static_cast<std::uint16_t>(*v);
    }
    [[nodiscard]] Result<std::uint16_t, BinaryError> read_u16_be() noexcept {
        auto v = read_integer<2, false>(); if (!v) return std::unexpected(v.error()); return static_cast<std::uint16_t>(*v);
    }
    [[nodiscard]] Result<std::uint32_t, BinaryError> read_u32_le() noexcept {
        auto v = read_integer<4, true>(); if (!v) return std::unexpected(v.error()); return static_cast<std::uint32_t>(*v);
    }
    [[nodiscard]] Result<std::uint32_t, BinaryError> read_u32_be() noexcept {
        auto v = read_integer<4, false>(); if (!v) return std::unexpected(v.error()); return static_cast<std::uint32_t>(*v);
    }
    [[nodiscard]] Result<std::uint64_t, BinaryError> read_u64_le() noexcept { return read_integer<8, true>(); }
    [[nodiscard]] Result<std::uint64_t, BinaryError> read_u64_be() noexcept { return read_integer<8, false>(); }
    [[nodiscard]] Result<std::uint64_t, BinaryError> read_varuint() noexcept {
        std::uint64_t value = 0;
        const std::size_t start = position_;
        const std::size_t count = remaining() < 10 ? remaining() : 10;
        for (std::size_t i = 0; i < count; ++i) {
            const unsigned char b = std::to_integer<unsigned char>(input_[start + i]);
            const unsigned char payload = static_cast<unsigned char>(b & 0x7f);
            if (i == 9 && payload > 1)
                return std::unexpected(BinaryError(BinaryErrorKind::overflow, start));
            value |= static_cast<std::uint64_t>(payload) << (i * 7);
            if ((b & 0x80) == 0) {
                if (i != 0 && payload == 0)
                    return std::unexpected(BinaryError(BinaryErrorKind::invalid_varint, start));
                position_ = start + i + 1;
                return value;
            }
        }
        if (count == 10)
            return std::unexpected(BinaryError(BinaryErrorKind::invalid_varint, start));
        return std::unexpected(BinaryError(BinaryErrorKind::insufficient_bytes, start));
    }
};

class BinaryWriter {
    MutableBytes output_;
    std::size_t position_ = 0;
    template <std::size_t N, bool Little>
    [[nodiscard]] Result<void, BinaryError> write_integer(std::uint64_t value) noexcept {
        if (N > output_.size() - position_)
            return std::unexpected(BinaryError(BinaryErrorKind::insufficient_bytes, position_));
        for (std::size_t i = 0; i < N; ++i) {
            const std::size_t shift_index = Little ? i : (N - 1 - i);
            output_[position_ + i] = static_cast<std::byte>((value >> (shift_index * 8)) & 0xffu);
        }
        position_ += N;
        return {};
    }
  public:
    explicit constexpr BinaryWriter(MutableBytes output) noexcept : output_(output) {}
    [[nodiscard]] constexpr std::size_t position() const noexcept { return position_; }
    [[nodiscard]] constexpr std::size_t remaining() const noexcept { return output_.size() - position_; }
    [[nodiscard]] MutableBytes remainder() & noexcept { return output_.subspan(position_); }
    [[nodiscard]] MutableBytes consumed() & noexcept { return output_.first(position_); }
    MutableBytes remainder() && = delete;
    MutableBytes consumed() && = delete;
    [[nodiscard]] Result<void, BinaryError> write_u8(std::uint8_t v) noexcept { return write_integer<1, true>(v); }
    [[nodiscard]] Result<void, BinaryError> write_u16_le(std::uint16_t v) noexcept { return write_integer<2, true>(v); }
    [[nodiscard]] Result<void, BinaryError> write_u16_be(std::uint16_t v) noexcept { return write_integer<2, false>(v); }
    [[nodiscard]] Result<void, BinaryError> write_u32_le(std::uint32_t v) noexcept { return write_integer<4, true>(v); }
    [[nodiscard]] Result<void, BinaryError> write_u32_be(std::uint32_t v) noexcept { return write_integer<4, false>(v); }
    [[nodiscard]] Result<void, BinaryError> write_u64_le(std::uint64_t v) noexcept { return write_integer<8, true>(v); }
    [[nodiscard]] Result<void, BinaryError> write_u64_be(std::uint64_t v) noexcept { return write_integer<8, false>(v); }
    [[nodiscard]] Result<void, BinaryError> write_varuint(std::uint64_t value) noexcept {
        std::array<std::byte, 10> encoded{};
        std::size_t count = 0;
        do {
            unsigned char b = static_cast<unsigned char>(value & 0x7fu);
            value >>= 7;
            if (value != 0) b = static_cast<unsigned char>(b | 0x80u);
            encoded[count++] = static_cast<std::byte>(b);
        } while (value != 0);
        if (count > output_.size() - position_)
            return std::unexpected(BinaryError(BinaryErrorKind::insufficient_bytes, position_));
        for (std::size_t i = 0; i < count; ++i) output_[position_ + i] = encoded[i];
        position_ += count;
        return {};
    }
};

} // namespace cx
