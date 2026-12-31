// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace cx::toml_native {

// Byte offsets are half-open; line/column are one-based Unicode scalar positions.
struct SourcePoint {
    std::size_t byte = 0;
    std::size_t line = 1;
    std::size_t column = 1;
};
struct SourceSpan {
    SourcePoint begin;
    SourcePoint end;
};
enum class SourceStatus { scalar, newline, end, invalid_utf8, lone_cr, coordinate_overflow };
struct SourceUnit {
    SourceStatus status;
    SourceSpan span;
    std::uint32_t scalar;
};

// Synchronous lexical cursor only. The source owner must remain live and
// unchanged while this cursor is used. Published spans do not own or borrow it.
class SourceCursor {
    std::string_view source_;
    SourcePoint point_;
    std::size_t bom_bytes_ = 0;
    unsigned char byte_at(std::size_t i) const noexcept;
public:
    explicit SourceCursor(std::string_view source) noexcept;
    SourcePoint point() const noexcept { return point_; }
    std::size_t bom_bytes() const noexcept { return bom_bytes_; }
    SourceUnit peek() const noexcept;
    SourceUnit consume() noexcept;
};

} // namespace cx::toml_native
