#pragma once
// SPDX-License-Identifier: Apache-2.0

#include "binary.hpp"
#include "buffer.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>

namespace cx {

// Borrows its input. The caller must keep the underlying bytes alive and must
// not invalidate them while this cursor or any returned view is in use.
class ByteCursor {
    Bytes input_;
    std::size_t position_ = 0;
    std::size_t base_ = 0;

    constexpr ByteCursor(Bytes input, std::size_t base) noexcept
        : input_(input), base_(base) {}

    template <class T>
    [[nodiscard]] Result<T, BinaryError>
    read_with(Result<T, BinaryError> (BinaryReader::*read)() noexcept) noexcept {
        BinaryReader reader(input_.subspan(position_));
        auto result = (reader.*read)();
        if (!result)
            return std::unexpected(BinaryError(result.error().kind(),
                                               offset() + result.error().byte_offset()));
        position_ += reader.position();
        return result;
    }

  public:
    explicit constexpr ByteCursor(Bytes input) noexcept : input_(input) {}

    // Position is relative to this cursor. Offset is relative to the original
    // input, including when reading from a nested subcursor.
    [[nodiscard]] constexpr std::size_t position() const noexcept { return position_; }
    [[nodiscard]] constexpr std::size_t offset() const noexcept { return base_ + position_; }
    [[nodiscard]] constexpr std::size_t remaining() const noexcept {
        return input_.size() - position_;
    }
    [[nodiscard]] constexpr bool empty() const noexcept { return remaining() == 0; }
    [[nodiscard]] Bytes remainder() & noexcept { return input_.subspan(position_); }
    [[nodiscard]] Bytes consumed() & noexcept { return input_.first(position_); }
    Bytes remainder() && = delete;
    Bytes consumed() && = delete;

    // Failed reads leave the cursor unchanged.
    [[nodiscard]] Result<Bytes, BinaryError> read_bytes(std::size_t count) noexcept {
        if (count > remaining())
            return std::unexpected(BinaryError(BinaryErrorKind::insufficient_bytes, offset()));
        auto bytes = input_.subspan(position_, count);
        position_ += count;
        return bytes;
    }

    [[nodiscard]] Result<ByteCursor, BinaryError> read_subcursor(std::size_t count) noexcept {
        const auto start = offset();
        auto bytes = read_bytes(count);
        if (!bytes) return std::unexpected(bytes.error());
        return ByteCursor(*bytes, start);
    }

    [[nodiscard]] Result<std::uint8_t, BinaryError> read_u8() noexcept {
        return read_with(&BinaryReader::read_u8);
    }
    [[nodiscard]] Result<std::uint16_t, BinaryError> read_u16_le() noexcept {
        return read_with(&BinaryReader::read_u16_le);
    }
    [[nodiscard]] Result<std::uint16_t, BinaryError> read_u16_be() noexcept {
        return read_with(&BinaryReader::read_u16_be);
    }
    [[nodiscard]] Result<std::uint32_t, BinaryError> read_u32_le() noexcept {
        return read_with(&BinaryReader::read_u32_le);
    }
    [[nodiscard]] Result<std::uint32_t, BinaryError> read_u32_be() noexcept {
        return read_with(&BinaryReader::read_u32_be);
    }
    [[nodiscard]] Result<std::uint64_t, BinaryError> read_u64_le() noexcept {
        return read_with(&BinaryReader::read_u64_le);
    }
    [[nodiscard]] Result<std::uint64_t, BinaryError> read_u64_be() noexcept {
        return read_with(&BinaryReader::read_u64_be);
    }
    [[nodiscard]] Result<std::uint64_t, BinaryError> read_varuint() noexcept {
        return read_with(&BinaryReader::read_varuint);
    }

    // A canonical varuint byte count followed by that many bytes. The entire
    // operation is atomic on failure, including consumption of the prefix.
    [[nodiscard]] Result<Bytes, BinaryError> read_length_prefixed() noexcept {
        return read_length_prefixed((std::numeric_limits<std::size_t>::max)());
    }

    // Reject a declared payload beyond the caller's byte limit without consuming
    // the prefix or payload. The error refers to the prefix's original offset.
    [[nodiscard]] Result<Bytes, BinaryError> read_length_prefixed(std::size_t max_payload) noexcept {
        auto trial = *this;
        auto length = trial.read_varuint();
        if (!length) return std::unexpected(length.error());
        if (*length > (std::numeric_limits<std::size_t>::max)())
            return std::unexpected(BinaryError(BinaryErrorKind::overflow, offset()));
        if (*length > max_payload)
            return std::unexpected(BinaryError(BinaryErrorKind::payload_limit, offset()));
        auto bytes = trial.read_bytes(static_cast<std::size_t>(*length));
        if (!bytes) return std::unexpected(bytes.error());
        *this = trial;
        return bytes;
    }

    [[nodiscard]] Result<ByteCursor, BinaryError> read_length_prefixed_cursor() noexcept {
        return read_length_prefixed_cursor((std::numeric_limits<std::size_t>::max)());
    }

    [[nodiscard]] Result<ByteCursor, BinaryError>
    read_length_prefixed_cursor(std::size_t max_payload) noexcept {
        auto trial = *this;
        auto bytes = trial.read_length_prefixed(max_payload);
        if (!bytes) return std::unexpected(bytes.error());
        const auto start = trial.offset() - bytes->size();
        *this = trial;
        return ByteCursor(*bytes, start);
    }
};

// Owns at most limit() bytes. Allocation failures follow Buffer's standard
// container behavior. Views are invalidated by writes that reallocate, clear,
// release, or destruction. Limit errors leave the writer unchanged.
class ByteWriter {
    Buffer buffer_;
    std::size_t limit_;

    [[nodiscard]] bool fits(std::size_t count) const noexcept {
        return count <= limit_ - buffer_.size();
    }
    [[nodiscard]] std::unexpected<BinaryError> full() const noexcept {
        return std::unexpected(BinaryError(BinaryErrorKind::insufficient_bytes, buffer_.size()));
    }

    template <class F>
    [[nodiscard]] Result<void, BinaryError> encode(F write) {
        std::array<std::byte, 10> scratch{};
        BinaryWriter writer{MutableBytes(scratch)};
        auto result = write(writer);
        if (!result) return std::unexpected(result.error());
        return append(Bytes(scratch).first(writer.position()));
    }

    // Source must remain valid across resize. Public byte writes first copy
    // their input so that writing a view of this writer also works.
    [[nodiscard]] Result<void, BinaryError> append(Bytes bytes) {
        if (!fits(bytes.size())) return full();
        if (bytes.empty()) return {};
        const auto start = buffer_.size();
        buffer_.resize(start + bytes.size());
        auto dest = buffer_.bytes().subspan(start);
        for (std::size_t i = 0; i < bytes.size(); ++i) dest[i] = bytes[i];
        return {};
    }

  public:
    explicit ByteWriter(std::size_t limit) noexcept : limit_(limit) {}
    ByteWriter(const ByteWriter &) = delete;
    ByteWriter &operator=(const ByteWriter &) = delete;
    ByteWriter(ByteWriter &&) noexcept = default;
    ByteWriter &operator=(ByteWriter &&) noexcept = default;

    [[nodiscard]] std::size_t size() const noexcept { return buffer_.size(); }
    [[nodiscard]] std::size_t position() const noexcept { return size(); }
    [[nodiscard]] std::size_t limit() const noexcept { return limit_; }
    [[nodiscard]] std::size_t remaining() const noexcept { return limit_ - size(); }
    [[nodiscard]] Bytes bytes() const & noexcept { return buffer_.bytes(); }
    Bytes bytes() const && = delete;
    void clear() noexcept { buffer_.clear(); }

    // Transfers ownership and resets the writer to an empty state with the
    // same limit.
    [[nodiscard]] Buffer release() noexcept { return std::move(buffer_); }

    [[nodiscard]] Result<void, BinaryError> write_bytes(Bytes bytes) {
        if (!fits(bytes.size())) return full();
        auto copy = Buffer::copy(bytes);
        return append(copy.bytes());
    }
    [[nodiscard]] Result<void, BinaryError> write_u8(std::uint8_t v) {
        return encode([v](BinaryWriter &w) { return w.write_u8(v); });
    }
    [[nodiscard]] Result<void, BinaryError> write_u16_le(std::uint16_t v) {
        return encode([v](BinaryWriter &w) { return w.write_u16_le(v); });
    }
    [[nodiscard]] Result<void, BinaryError> write_u16_be(std::uint16_t v) {
        return encode([v](BinaryWriter &w) { return w.write_u16_be(v); });
    }
    [[nodiscard]] Result<void, BinaryError> write_u32_le(std::uint32_t v) {
        return encode([v](BinaryWriter &w) { return w.write_u32_le(v); });
    }
    [[nodiscard]] Result<void, BinaryError> write_u32_be(std::uint32_t v) {
        return encode([v](BinaryWriter &w) { return w.write_u32_be(v); });
    }
    [[nodiscard]] Result<void, BinaryError> write_u64_le(std::uint64_t v) {
        return encode([v](BinaryWriter &w) { return w.write_u64_le(v); });
    }
    [[nodiscard]] Result<void, BinaryError> write_u64_be(std::uint64_t v) {
        return encode([v](BinaryWriter &w) { return w.write_u64_be(v); });
    }
    [[nodiscard]] Result<void, BinaryError> write_varuint(std::uint64_t v) {
        return encode([v](BinaryWriter &w) { return w.write_varuint(v); });
    }

    // Writes a canonical varuint byte count and its payload as one operation.
    [[nodiscard]] Result<void, BinaryError> write_length_prefixed(Bytes bytes) {
        if (bytes.size() > (std::numeric_limits<std::uint64_t>::max)())
            return std::unexpected(BinaryError(BinaryErrorKind::overflow, size()));
        std::array<std::byte, 10> scratch{};
        BinaryWriter writer{MutableBytes(scratch)};
        auto result = writer.write_varuint(static_cast<std::uint64_t>(bytes.size()));
        if (!result) return std::unexpected(result.error());
        const auto prefix = writer.position();
        if (prefix > remaining() || bytes.size() > remaining() - prefix) return full();
        auto copy = Buffer::copy(bytes);
        const auto start = size();
        buffer_.resize(start + prefix + copy.size());
        auto dest = buffer_.bytes().subspan(start);
        for (std::size_t i = 0; i < prefix; ++i) dest[i] = scratch[i];
        auto payload = copy.bytes();
        for (std::size_t i = 0; i < payload.size(); ++i) dest[prefix + i] = payload[i];
        return {};
    }
};

} // namespace cx
