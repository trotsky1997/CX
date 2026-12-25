// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cx::fmt {
enum class Language { c, cpp, cpp2, toml, capnp, json, markdown };
enum class Newline { preserve, lf, crlf };
enum class Bias { left, right };
enum class BraceStyle { preserve, attach, allman };
struct ByteRange { std::size_t begin = 0, end = 0; };
struct Position { std::size_t line = 1, column = 1; };
struct Diagnostic {
    std::string code, message;
    ByteRange range;
    Position position;
    bool error = true;
};
struct Edit { ByteRange range; std::string replacement; };
struct Style {
    // A zero column limit disables width-driven wrapping.
    unsigned indent_width = 4, continuation_indent = 4, column_limit = 100;
    unsigned maximum_blank_lines = 1;
    bool use_tabs = false, break_blocks = true, final_newline = true;
    bool preserve_uppercase_macros = true;
    Newline newline = Newline::preserve;
    std::vector<std::string> macros;
    bool sort_includes = false;
    BraceStyle brace_style = BraceStyle::preserve;
};
struct Result {
    bool ok = true;
    std::string text;
    std::vector<Edit> edits;
    std::vector<Diagnostic> diagnostics;
    std::optional<ByteRange> effective_range;
};
struct Configuration {
    bool ok = true, include_generated = false;
    Style style;
    std::vector<std::string> exclude;
    std::vector<Diagnostic> diagnostics;
};

std::optional<Language> language_for_path(std::string_view filename);
std::string_view language_name(Language language);
Result format(std::string_view source, Language language, const Style& style = {},
              std::optional<ByteRange> range = std::nullopt);
Configuration parse_config(std::string_view source);
std::string apply_edits(std::string_view source, const std::vector<Edit>& edits);
std::size_t map_offset(std::size_t offset, const std::vector<Edit>& edits, Bias bias = Bias::right);
// One-based scalar coordinates; LF, CRLF and standalone CR delimit lines.
Position position_at(std::string_view source, std::size_t offset);
bool matches_path(std::string_view path, std::string_view pattern);
std::string unified_diff(std::string_view before, std::string_view after, std::string_view filename);
} // namespace cx::fmt
