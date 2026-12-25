// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cxfmt.hpp"

namespace cx::fmt::detail {
enum class Kind { word, number, literal, punctuation, line_comment, block_comment, directive, opaque };
struct Token {
    Kind kind = Kind::word;
    std::size_t begin = 0, end = 0;
    std::string_view text;
    bool disabled = false;
};
struct Document {
    std::vector<Token> tokens;
    std::vector<Diagnostic> diagnostics;
};
struct Layout {
    Document document;
    // N tokens have N+1 whitespace gaps. Token text remains source-owned.
    std::vector<std::string> gaps;
};
std::string_view directive_name(std::string_view line);
Document lex_cpp(std::string_view source, const Style& style);
Layout layout_cpp(std::string_view source, Language language, const Style& style,
                  std::string_view newline);
Layout layout_capnp(std::string_view source, const Style& style, std::string_view newline);
Layout layout_toml(std::string_view source, const Style& style, std::string_view newline);
std::string indentation(const Style& style, unsigned depth, unsigned continuation = 0);
Diagnostic diagnostic(std::string_view source, std::string code, std::string message,
                      std::size_t begin, std::size_t end);
} // namespace cx::fmt::detail
