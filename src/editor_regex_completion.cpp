// SPDX-License-Identifier: Apache-2.0
#include "editor_regex_completion.hpp"
#include "editor_protocol.hpp"
#include "config_patterns.hpp"

#include <array>
#include <cctype>
#include <string_view>
#include <vector>

namespace cx::editor {
namespace {

struct KeySpec {
    std::string_view name;
    std::string_view detail;
    std::string_view value;
};

constexpr std::array<KeySpec, 5> keys{{
    {"engine", "Regex engine", "\"linear\""},
    {"mode", "Pattern matching mode", "\"search\""},
    {"regex", "Regular expression source", "\"\""},
    {"max-steps", "Maximum linear regex execution steps", "100000"},
    {"flags", "Regex flags", "[]"}
}};

bool ident(char c) {
    const auto u = static_cast<unsigned char>(c);
    return std::isalnum(u) || c == '_' || c == '-';
}

bool space(char c) {
    return std::isspace(static_cast<unsigned char>(c)) != 0;
}

// TOML literal strings end at the next single quote. Only basic strings
// interpret backslashes as escapes.
struct TomlLex {
    char quote = 0;
    bool escaped = false, comment = false;

    bool code(char c) {
        if (comment) {
            if (c == '\n') comment = false;
            return false;
        }
        if (quote) {
            if (escaped) escaped = false;
            else if (quote == '"' && c == '\\') escaped = true;
            else if (c == quote) quote = 0;
            return false;
        }
        if (c == '#') { comment = true; return false; }
        if (c == '"' || c == '\'') { quote = c; return false; }
        return true;
    }
};

// Find the innermost inline table at the cursor and its matching closing brace.
std::optional<std::pair<std::size_t, std::size_t>> enclosing_object(
    const string& text, std::size_t cursor) {
    std::vector<std::size_t> stack;
    TomlLex lex;
    for (std::size_t i = 0; i < text.size() && i < cursor; ++i) {
        if (!lex.code(text[i])) continue;
        if (text[i] == '{') stack.push_back(i);
        else if (text[i] == '}' && !stack.empty()) stack.pop_back();
    }
    if (stack.empty()) return std::nullopt;
    const auto open = stack.back();
    std::size_t depth = 1;
    for (std::size_t i = cursor; i < text.size(); ++i) {
        if (!lex.code(text[i])) continue;
        if (text[i] == '{') ++depth;
        else if (text[i] == '}' && --depth == 0) return std::pair{open, i};
    }
    return std::pair{open, text.size()};
}

bool assigned_pattern_field(const string& text, std::size_t at) {
    while (at && space(text[at - 1])) --at;
    if (!at || text[at - 1] != '=') return false;
    --at;
    while (at && space(text[at - 1])) --at;
    // Simple quoted TOML keys can name the same schema field as bare keys.
    // Escaped keys are intentionally not decoded by this lexical helper.
    const char quote = at && (text[at - 1] == '"' || text[at - 1] == '\'') ? text[--at] : 0;
    const auto end = at;
    while (at && ident(text[at - 1])) --at;
    if (quote && (!at || text[at - 1] != quote || (at > 1 && text[at - 2] == '\\'))) return false;
    const auto field = std::string_view(text).substr(at, end - at);
    return field == "include" || field == "exclude" || field == "includes" || field == "excludes" ||
           field == "pattern" || field == "patterns" || field == "source" || field == "sources" ||
           field == "sourcesRelease" || field == "files";
}

bool pattern_object(const string& text, std::size_t open) {
    if (assigned_pattern_field(text, open)) return true;
    struct Delimiter { char kind; bool pattern_array; };
    std::vector<Delimiter> stack;
    TomlLex lex;
    for (std::size_t i = 0; i <= open; ++i) {
        const char c = text[i];
        if (!lex.code(c)) continue;
        if (i == open)
            return !stack.empty() && stack.back().kind == '[' && stack.back().pattern_array;
        if (c == '[' || c == '{')
            stack.push_back({c, c == '[' && assigned_pattern_field(text, i)});
        else if (c == ']' || c == '}') {
            if (!stack.empty()) stack.pop_back();
        }
    }
    return false;
}

std::optional<std::size_t> cursor_offset(const string& text, const Json& position) {
    try {
        if (!position.is_object() || !position.contains("line") ||
            !position.contains("character")) return std::nullopt;
        const auto offset = position_offset(text, position);
        if (offset > text.size()) return std::nullopt;
        return offset;
    } catch (...) { return std::nullopt; }
}

std::optional<std::pair<std::size_t,std::size_t>> key_span(
    const string& text, std::size_t cursor, std::size_t open) {
    std::size_t segment = open + 1;
    unsigned nested = 0;
    bool assignment = false;
    TomlLex lex;
    for (std::size_t i = open + 1; i < cursor; ++i) {
        const char c = text[i];
        if (!lex.code(c)) continue;
        if (c == '[' || c == '{') { ++nested; continue; }
        if (c == ']' || c == '}') { if (nested) --nested; continue; }
        if (!nested && c == '=') assignment = true;
        if (!nested && c == ',') { segment = i + 1; assignment = false; }
    }
    if (assignment || nested || lex.comment) return std::nullopt;
    auto first = segment;
    while (first < cursor && space(text[first])) ++first;
    const char quote = first < text.size() && (text[first] == '"' || text[first] == '\'') ? text[first++] : 0;
    if (lex.quote && lex.quote != quote) return std::nullopt;
    auto end = first;
    while (end < text.size() && ident(text[end])) ++end;
    // Replace only the simple quoted key's contents, never its delimiters.
    // Incomplete or escaped strings do not establish an exact key span.
    if (quote && (end >= text.size() || text[end] != quote)) return std::nullopt;
    if (cursor < first || cursor > end) return std::nullopt;
    return std::pair{first,end};
}

Json lsp_range(const string& text, std::size_t begin, std::size_t end) {
    return Json{{"start", offset_position(text, begin)},
                {"end", offset_position(text, end)}};
}

} // namespace

Json regex_pattern_completions(const string& text, const Json& position) {
    const auto cursor = cursor_offset(text, position);
    if (!cursor) return Json::array();
    const auto object = enclosing_object(text, *cursor);
    if (!object || !pattern_object(text, object->first)) return Json::array();
    const auto span = key_span(text, *cursor, object->first);
    if (!span) return Json::array();
    const auto prefix = text.substr(span->first, *cursor - span->first);
    Json result = Json::array();
    for (const auto& key : keys) {
        if (key.name.substr(0, prefix.size()) != prefix) continue;
        result.push_back(Json{
            {"label", key.name}, {"kind", 10}, {"detail", key.detail},
            {"filterText", key.name},
            {"textEdit", Json{{"range", lsp_range(text, span->first, span->second)},
                              {"newText", string(key.name)}}}
        });
    }
    return result;
}

std::optional<Json> regex_pattern_location(const string& uri,
                                           const string& text,
                                           const Json& position) {
    const auto cursor = cursor_offset(text, position);
    if (!cursor) return std::nullopt;
    const auto object = enclosing_object(text, *cursor);
    if (!object || !pattern_object(text, object->first)) return std::nullopt;
    const auto span = key_span(text, *cursor, object->first);
    if (!span) return std::nullopt;
    const auto name = text.substr(span->first, span->second - span->first);
    for (const auto& key : keys) {
        if (name == key.name)
            return Json{{"uri", uri}, {"range", lsp_range(text, span->first, span->second)}};
    }
    return std::nullopt;
}

} // namespace cx::editor
