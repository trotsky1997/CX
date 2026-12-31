// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_internal.hpp"
#include "cxfmt_owned_view.hpp"
#include "native_toml_parser.hpp"
#include <algorithm>
#include <cstdint>
#include <set>
#include <utility>

namespace cx::fmt {
namespace {
using toml_native::Node;
using toml_native::NodeKind;
using toml_native::Tree;
using toml_native::no_node;

const char* parse_message(toml_native::ParseError code) {
    using toml_native::ParseError;
    switch (code) {
    case ParseError::lexical: return "invalid TOML character, key or string";
    case ParseError::expected_key: return "expected a TOML key";
    case ParseError::expected_equal: return "expected '=' after the TOML key";
    case ParseError::expected_value: return "expected a TOML value";
    case ParseError::expected_comma_or_close: return "expected a comma or closing delimiter";
    case ParseError::inline_newline: return "unexpected comment or newline in an inline table";
    case ParseError::duplicate_key: return "duplicate TOML key";
    case ParseError::table_conflict: return "conflicting TOML table definition";
    case ParseError::invalid_scalar: return "invalid TOML scalar";
    case ParseError::unsupported_scalar: return "TOML scalar exceeds supported representation";
    case ParseError::resource_limit: return "TOML document exceeds parser limits";
    case ParseError::expected_line_end: return "expected end of TOML line";
    case ParseError::expected_header_close: return "expected closing TOML table bracket";
    case ParseError::none: break;
    }
    return "invalid TOML document";
}

bool parse_toml_source(std::string_view source, Tree& tree, std::vector<Diagnostic>& diagnostics) {
    toml_native::ParseDiagnostic error;
    if (toml_native::parse_document(source, tree, error)) return true;
    const auto begin = error.point.byte;
    diagnostics.push_back(detail::diagnostic(source, "CXFMT201", parse_message(error.code), begin, begin));
    return false;
}

// Preserve the existing config conversions. An integer setting can also
// receive a boolean or an exactly integral float. Check its small allowed
// range before casting, including for NaN, infinities and oversized values.
bool unsigned_setting(const Node& value, unsigned maximum, unsigned& result) {
    if (value.kind == NodeKind::boolean) result = value.scalar.boolean ? 1 : 0;
    else if (value.kind == NodeKind::integer) {
        if (value.scalar.integer < 0 || value.scalar.integer > maximum) return false;
        result = static_cast<unsigned>(value.scalar.integer);
    } else if (value.kind == NodeKind::floating) {
        const auto number = value.scalar.floating;
        if (!value.scalar.floatingFinite || !(number >= 0 && number <= maximum)) return false;
        result = static_cast<unsigned>(number);
        if (number != static_cast<double>(result)) return false;
    } else return false;
    return true;
}

bool boolean_setting(const Node& value, bool& result) {
    if (value.kind == NodeKind::boolean) result = value.scalar.boolean;
    else if (value.kind == NodeKind::integer) result = value.scalar.integer != 0;
    else return false;
    return true;
}
} // namespace

namespace detail {
Layout layout_toml(std::string_view source, const Style& style, std::string_view newline) {
    Layout output;
    {
        Tree tree;
        if (!parse_toml_source(source, tree, output.document.diagnostics)) return output;
    }
    auto& tokens = output.document.tokens;
    bool disabled = false;
    std::size_t at = 0;
    auto add = [&](Kind kind, std::size_t begin, std::size_t end) { tokens.push_back({kind, begin, end, source.substr(begin, end-begin), disabled}); };
    if (source.starts_with("\xef\xbb\xbf")) { add(Kind::opaque, 0, 3); at = 3; }
    while (at < source.size()) {
        if (source[at] == ' ' || source[at] == '\t' || source[at] == '\r' || source[at] == '\n') { ++at; continue; }
        const auto begin = at;
        if (source[at] == '#') {
            const auto end = source.find_first_of("\r\n", at);
            at = end == std::string_view::npos ? source.size() : end;
            const auto text = source.substr(begin, at-begin);
            if (text.find("cxfmt: off") != std::string_view::npos || text.find("cxfmt off") != std::string_view::npos) disabled = true;
            add(Kind::line_comment, begin, at);
            if (text.find("cxfmt: on") != std::string_view::npos || text.find("cxfmt on") != std::string_view::npos) disabled = false;
        } else if (source[at] == '\'' || source[at] == '"') {
            const auto quote = source[at];
            const auto delimiter = quote == '"' ? "\"\"\"" : "'''";
            const bool triple = source.substr(at, 3) == delimiter;
            at += triple ? 3 : 1;
            while (at < source.size()) {
                if (quote == '"' && source[at] == '\\') { at = std::min(source.size(), at+2); continue; }
                if (triple && source.substr(at, 3) == delimiter) {
                    at += 3;
                    // Four/five consecutive quotes include one/two literal quotes.
                    while (at < source.size() && source[at] == quote) ++at;
                    break;
                }
                if (!triple && source[at] == quote) { ++at; break; }
                ++at;
            }
            add(Kind::literal, begin, at);
        } else if (std::string_view("[]=,{}").find(source[at]) != std::string_view::npos) {
            ++at; add(Kind::punctuation, begin, at);
        } else {
            ++at;
            while (at < source.size() && std::string_view(" \t\r\n[]=,{}#\"'").find(source[at]) == std::string_view::npos) ++at;
            add(Kind::word, begin, at);
        }
    }
    output.gaps.resize(tokens.size()+1);
    unsigned depth = 0;
    bool table = false;
    std::size_t previous_end = 0;
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        const auto& token = tokens[i];
        const auto old = source.substr(previous_end, token.begin-previous_end);
        const bool line = !i || old.find('\n') != std::string_view::npos;
        const auto previous = i ? tokens[i-1].text : std::string_view{};
        if (line) table = depth == 0 && token.text == "[";
        if (!table && (token.text == "]" || token.text == "}") && depth) --depth;
        std::string gap;
        if (line) {
            if (i) {
                gap = own_format_bytes(newline);
                const auto count = static_cast<unsigned>(std::count(old.begin(), old.end(), '\n'));
                for (unsigned n = 1; n < count && n <= style.maximum_blank_lines; ++n) append_format_bytes(gap, newline);
            }
            gap += indentation(style, depth);
        } else {
            bool separated = true;
            // A key separator can share a token with either bare key.
            // Keep quoted components tight on both the first and later
            // passes, without splitting decimal values or quoted dots.
            if (token.text == "," || token.text == "]" ||
                token.text.starts_with(".") || previous.ends_with(".")) separated = false;
            else if (previous == "[" || (table && token.text == "[")) separated = false;
            else if (token.text == "}" && previous == "{") separated = false;
            else if (token.text == "=" || previous == "=" || previous == "," || previous == "{" || token.text == "}") separated = true;
            if (token.kind == Kind::line_comment) gap = "  ";
            else gap = separated ? " " : "";
        }
        if (token.text == "\xef\xbb\xbf" || previous == "\xef\xbb\xbf") gap.clear();
        if (token.disabled || (i && tokens[i-1].disabled)) gap = own_format_bytes(old);
        output.gaps[i] = std::move(gap);
        if (!table && (token.text == "[" || token.text == "{")) ++depth;
        previous_end = token.end;
    }
    if (!tokens.empty() && tokens.back().disabled) output.gaps.back() = own_format_bytes(source.substr(previous_end));
    else output.gaps.back() = !tokens.empty() && style.final_newline ? own_format_bytes(newline) : std::string{};
    return output;
}
} // namespace detail

Configuration parse_config(std::string_view source) {
    Configuration output;
    Tree tree;
    if (!parse_toml_source(source, tree, output.diagnostics)) {
        output.ok = false;
        return output;
    }
    auto problem = [&](const Node& node, std::string message) {
        const auto point = node.span.begin;
        // The TOML cursor consumes a BOM as metadata. CXFMT counts it as
        // a scalar on line one. Use the recorded point, never rescan every
        // prefix when a config contains many invalid fields.
        const auto bom = point.line == 1 && source.starts_with("\xef\xbb\xbf");
        output.ok = false;
        output.diagnostics.push_back({"CXFMT202", std::move(message), {point.byte, point.byte},
                                      {point.line, point.column + (bom ? 1u : 0u)}, true});
    };
    auto strings = [&](const Node& node, std::vector<std::string>& destination, const char* name) {
        if (node.kind != NodeKind::array) {
            problem(node, std::string(name) + " must be an array of strings");
            return;
        }
        for (auto id = node.first_child; id != no_node; id = tree.entry(id).next) {
            const auto& item = tree.node(tree.entry(id).value);
            if (item.kind != NodeKind::string) problem(item, std::string(name) + " entries must be strings");
            else if (item.text.empty() || item.text.find_first_of("\r\n") != std::string::npos ||
                     item.text.find('\0') != std::string::npos)
                problem(item, std::string(name) + " entries must be nonempty single-line strings");
            else destination.push_back(item.text);
        }
    };
    auto exclude = no_node;
    auto generated = no_node;
    auto style = no_node;
    for (auto id = tree.node(0).first_child; id != no_node; id = tree.entry(id).next) {
        const auto& entry = tree.entry(id);
        if (entry.key == "exclude") exclude = entry.value;
        else if (entry.key == "generated") generated = entry.value;
        else if (entry.key == "style") style = entry.value;
        else problem(tree.node(entry.value), "unknown CXFMT configuration field: " + entry.key);
    }
    if (exclude != no_node) strings(tree.node(exclude), output.exclude, "exclude");
    if (generated != no_node && !boolean_setting(tree.node(generated), output.include_generated))
        problem(tree.node(generated), "generated must be boolean");
    if (style == no_node) return output;
    const auto& table = tree.node(style);
    if (table.kind != NodeKind::table) {
        problem(table, "style must be a table");
        return output;
    }
    std::set<std::string> names;
    for (auto id = table.first_child; id != no_node; id = tree.entry(id).next) {
        const auto& entry = tree.entry(id);
        const auto& value = tree.node(entry.value);
        auto name = entry.key;
        if (name == "indentWidth") name = "indent-width";
        if (name == "continuationIndent") name = "continuation-indent";
        if (name == "columnLimit") name = "column-limit";
        if (name == "maximumBlankLines") name = "maximum-blank-lines";
        if (name == "useTabs") name = "use-tabs";
        if (name == "breakBlocks") name = "break-blocks";
        if (name == "finalNewline") name = "final-newline";
        if (name == "preserveUppercaseMacros") name = "preserve-uppercase-macros";
        if (name == "includeOrder") name = "include-order";
        if (!names.insert(name).second) { problem(value, "duplicate CXFMT style field alias: " + name); continue; }
        auto integer = [&](unsigned& destination, unsigned minimum, unsigned maximum, bool allow_zero) {
            unsigned number = 0;
            if (!unsigned_setting(value, maximum, number) || (number < minimum && !(allow_zero && number == 0)))
                problem(value, name + " is outside its supported integer range");
            else destination = number;
        };
        auto boolean = [&](bool& destination) {
            if (!boolean_setting(value, destination)) problem(value, name + " must be boolean");
        };
        if (name == "indent-width") integer(output.style.indent_width, 1, 16, false);
        else if (name == "continuation-indent") integer(output.style.continuation_indent, 0, 32, false);
        else if (name == "column-limit") integer(output.style.column_limit, 20, 1000, true);
        else if (name == "maximum-blank-lines") integer(output.style.maximum_blank_lines, 0, 4, false);
        else if (name == "use-tabs") boolean(output.style.use_tabs);
        else if (name == "break-blocks") boolean(output.style.break_blocks);
        else if (name == "brace-style") {
            const auto& text = value.text;
            if (value.kind != NodeKind::string || (text != "preserve" && text != "attach" && text != "allman"))
                problem(value, "brace-style must be preserve, attach or allman");
            else output.style.brace_style = text == "allman" ? BraceStyle::allman :
                                            text == "attach" ? BraceStyle::attach : BraceStyle::preserve;
        } else if (name == "final-newline") boolean(output.style.final_newline);
        else if (name == "preserve-uppercase-macros") boolean(output.style.preserve_uppercase_macros);
        else if (name == "macros") strings(value, output.style.macros, "macros");
        else if (name == "newline") {
            const auto& text = value.text;
            if (value.kind != NodeKind::string || (text != "preserve" && text != "lf" && text != "crlf"))
                problem(value, "newline must be preserve, lf or crlf");
            else output.style.newline = text == "lf" ? Newline::lf : text == "crlf" ? Newline::crlf : Newline::preserve;
        } else if (name == "include-order") {
            const auto& order = value.text;
            if (value.kind != NodeKind::string || (order != "preserve" && order != "sort"))
                problem(value, "include-order must be preserve or explicit sort");
            else output.style.sort_includes = order == "sort";
        } else problem(value, "unknown CXFMT style field: " + name);
    }
    return output;
}
} // namespace cx::fmt
