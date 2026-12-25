#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "text.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace cx {

enum class Utf8LineErrorCode : std::uint8_t {
    invalid_utf8,
    line_too_long,
    already_finished,
};

// Absolute stream offset: invalid sequence start, first over-limit byte, or
// current stream end when an operation is attempted after finish().
class Utf8LineError {
    Utf8LineErrorCode kind_;
    std::size_t byte_offset_;

  public:
    constexpr Utf8LineError(Utf8LineErrorCode kind, std::size_t byte_offset) noexcept
        : kind_(kind), byte_offset_(byte_offset) {}
    [[nodiscard]] constexpr Utf8LineErrorCode kind() const noexcept { return kind_; }
    [[nodiscard]] constexpr std::size_t byte_offset() const noexcept { return byte_offset_; }
    constexpr bool operator==(const Utf8LineError &) const noexcept = default;
};

struct Utf8Line {
    std::size_t byte_offset{};
    std::string text;
};

// LF and CRLF delimited strict UTF-8. Lone CR is data; line offsets point to
// the first byte after the prior LF. A CR before LF is excluded from text and
// from the length limit. finish() emits a final non-empty line only.
class Utf8Lines {
    std::size_t max_line_bytes_;
    std::size_t stream_offset_{};
    std::size_t line_offset_{};
    std::string pending_;
    std::vector<Utf8Line> ready_;
    std::uint32_t scalar_{};
    std::uint32_t minimum_{};
    std::size_t sequence_offset_{};
    std::uint8_t remaining_{};
    bool finished_{};

    [[nodiscard]] Result<void, Utf8LineError> append_byte(unsigned char byte,
                                                           std::size_t offset) {
        // A trailing CR can temporarily exceed the line budget if the next
        // byte is LF. If this is not LF, that CR was the first excess byte.
        if (pending_.size() > max_line_bytes_)
            return std::unexpected(Utf8LineError(Utf8LineErrorCode::line_too_long, offset - 1));
        pending_.push_back(static_cast<char>(byte));
        if (remaining_ == 0) {
            if (byte <= 0x7f) {
                if (pending_.size() > max_line_bytes_ && byte != '\r')
                    return std::unexpected(Utf8LineError(Utf8LineErrorCode::line_too_long, offset));
                return {};
            }
            sequence_offset_ = offset;
            if (byte >= 0xc2 && byte <= 0xdf) {
                scalar_ = byte & 0x1f; minimum_ = 0x80; remaining_ = 1;
            } else if (byte >= 0xe0 && byte <= 0xef) {
                scalar_ = byte & 0x0f; minimum_ = 0x800; remaining_ = 2;
            } else if (byte >= 0xf0 && byte <= 0xf4) {
                scalar_ = byte & 0x07; minimum_ = 0x10000; remaining_ = 3;
            } else {
                return std::unexpected(Utf8LineError(Utf8LineErrorCode::invalid_utf8, offset));
            }
        } else {
            if (!detail::is_utf8_continuation(byte))
                return std::unexpected(Utf8LineError(Utf8LineErrorCode::invalid_utf8,
                                                     sequence_offset_));
            scalar_ = (scalar_ << 6) | (byte & 0x3f);
            --remaining_;
            if (remaining_ == 0 && (scalar_ < minimum_ || scalar_ > 0x10ffff ||
                                    (scalar_ >= 0xd800 && scalar_ <= 0xdfff)))
                return std::unexpected(Utf8LineError(Utf8LineErrorCode::invalid_utf8,
                                                     sequence_offset_));
        }
        if (pending_.size() > max_line_bytes_ && byte != '\r')
            return std::unexpected(Utf8LineError(Utf8LineErrorCode::line_too_long, offset));
        return {};
    }

    void emit_line(std::size_t next_offset) {
        ready_.push_back(Utf8Line{line_offset_, std::move(pending_)});
        pending_.clear();
        line_offset_ = next_offset;
    }

  public:
    explicit Utf8Lines(std::size_t max_line_bytes) : max_line_bytes_(max_line_bytes) {}

    [[nodiscard]] Result<std::vector<Utf8Line>, Utf8LineError> push(Bytes chunk) {
        if (finished_)
            return std::unexpected(Utf8LineError(Utf8LineErrorCode::already_finished,
                                                 stream_offset_));
        ready_.clear();
        for (const std::byte raw : chunk) {
            const auto byte = std::to_integer<unsigned char>(raw);
            const std::size_t at = stream_offset_++;
            if (byte == '\n') {
                if (remaining_ != 0)
                    return std::unexpected(Utf8LineError(Utf8LineErrorCode::invalid_utf8,
                                                         sequence_offset_));
                const bool cr = !pending_.empty() && pending_.back() == '\r';
                if (cr) pending_.pop_back();
                if (pending_.size() > max_line_bytes_)
                    return std::unexpected(Utf8LineError(Utf8LineErrorCode::line_too_long,
                                                         at - 1));
                emit_line(at + 1);
            } else {
                auto result = append_byte(byte, at);
                if (!result) return std::unexpected(result.error());
            }
        }
        return std::move(ready_);
    }

    [[nodiscard]] Result<std::vector<Utf8Line>, Utf8LineError> finish() {
        if (finished_)
            return std::unexpected(Utf8LineError(Utf8LineErrorCode::already_finished,
                                                 stream_offset_));
        ready_.clear();
        if (remaining_ != 0)
            return std::unexpected(Utf8LineError(Utf8LineErrorCode::invalid_utf8,
                                                 sequence_offset_));
        if (pending_.size() > max_line_bytes_)
            return std::unexpected(Utf8LineError(Utf8LineErrorCode::line_too_long,
                                                 stream_offset_ - 1));
        if (!pending_.empty()) emit_line(stream_offset_);
        finished_ = true;
        return std::move(ready_);
    }
};

} // namespace cx
