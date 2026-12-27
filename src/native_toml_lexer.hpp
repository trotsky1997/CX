// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_toml_source.hpp"
#include <string>

namespace cx::toml_native {
enum class LexMode { key, value };
enum class LexKind {
    end, horizontal, newline, comment, equal, dot, comma,
    square_open, square_close, brace_open, brace_close, bare_key, string, scalar, error
};
enum class LexError {
    none, invalid_utf8, lone_cr, coordinate_overflow, raw_control, invalid_key,
    unterminated_string, newline_in_string, multiline_key, invalid_escape,
    invalid_unicode_escape, quote_run
};
struct LexToken {
    LexKind kind = LexKind::end;
    SourceSpan span;
    LexError error = LexError::none;
    SourcePoint error_point;
    std::string decoded; // Owns the decoded key or string only; other tokens use span.
};

// The source owner remains live/unmutated during synchronous lexing.
// Failure is terminal and never publishes partial decoded text.
class Lexer {
    std::string_view source_;
    SourceCursor cursor_;
    LexError failure_ = LexError::none;
    SourcePoint failure_point_;
    bool fail(LexToken& token, LexError error, SourcePoint point);
    bool source_fail(LexToken& token, SourceUnit unit);
    bool finish(LexToken& token, LexKind kind);
    bool quoted(LexMode mode, LexToken& token, std::uint32_t quote);
    bool escape(LexToken& token, bool multiline);
    void append_raw(LexToken& token, SourceUnit unit);
    static void append_scalar(LexToken& token, std::uint32_t code);
    bool date_space(SourcePoint begin, SourcePoint at) const noexcept;
public:
    explicit Lexer(std::string_view source) noexcept : source_(source), cursor_(source) {}
    bool next(LexMode mode, LexToken& token);
    std::size_t bom_bytes() const noexcept { return cursor_.bom_bytes(); }
};
} // namespace cx::toml_native
