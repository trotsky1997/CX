// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_internal.hpp"
#include <toml++/toml.hpp>
#include <algorithm>
#include <cstdint>
#include <set>

namespace cx::fmt {
namespace {
std::size_t offset(std::string_view source, std::size_t line, std::size_t column) {
    std::size_t at = 0;
    for (std::size_t n = 1; n < line && at < source.size(); ++n) {
        const auto next = source.find('\n', at);
        at = next == std::string_view::npos ? source.size() : next+1;
    }
    for (std::size_t n = 1; n < column && at < source.size(); ++n) {
        ++at;
        while (at < source.size() && (static_cast<unsigned char>(source[at]) & 0xc0) == 0x80) ++at;
    }
    return at;
}
Diagnostic parse_error(std::string_view source, const toml::parse_error& error) {
    const auto begin = offset(source, error.source().begin.line, error.source().begin.column);
    return detail::diagnostic(source, "CXFMT201", std::string(error.description()), begin, begin);
}
} // namespace

namespace detail {
Layout layout_toml(std::string_view source, const Style& style, std::string_view newline) {
    Layout output;
    try { (void)toml::parse(source); }
    catch (const toml::parse_error& error) { output.document.diagnostics.push_back(parse_error(source, error)); return output; }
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
            const bool triple = source.substr(at, 3) == std::string(3, quote);
            at += triple ? 3 : 1;
            while (at < source.size()) {
                if (quote == '"' && source[at] == '\\') { at = std::min(source.size(), at+2); continue; }
                if (triple && source.substr(at, 3) == std::string(3, quote)) {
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
                gap = newline;
                const auto count = static_cast<unsigned>(std::count(old.begin(), old.end(), '\n'));
                for (unsigned n = 1; n < count && n <= style.maximum_blank_lines; ++n) gap += newline;
            }
            gap += indentation(style, depth);
        } else {
            bool separated = true;
            if (token.text == "," || token.text == "]" || token.text == "." || previous == ".") separated = false;
            else if (previous == "[" || (table && token.text == "[")) separated = false;
            else if (token.text == "}" && previous == "{") separated = false;
            else if (token.text == "=" || previous == "=" || previous == "," || previous == "{" || token.text == "}") separated = true;
            if (token.kind == Kind::line_comment) gap = "  ";
            else gap = separated ? " " : "";
        }
        if (token.text == "\xef\xbb\xbf" || previous == "\xef\xbb\xbf") gap.clear();
        if (token.disabled || (i && tokens[i-1].disabled)) gap = old;
        output.gaps[i] = std::move(gap);
        if (!table && (token.text == "[" || token.text == "{")) ++depth;
        previous_end = token.end;
    }
    if (!tokens.empty() && tokens.back().disabled) output.gaps.back() = source.substr(previous_end);
    else output.gaps.back() = !tokens.empty() && style.final_newline ? std::string(newline) : "";
    return output;
}
} // namespace detail

Configuration parse_config(std::string_view source) {
    Configuration output;
    auto problem = [&](const toml::node& node, std::string message) {
        const auto begin = offset(source, node.source().begin.line, node.source().begin.column);
        output.ok = false;
        output.diagnostics.push_back(detail::diagnostic(source, "CXFMT202", std::move(message), begin, begin));
    };
    try {
        const auto config = toml::parse(source);
        for (const auto& [key, value] : config) {
            const auto name = key.str();
            if (name != "style" && name != "exclude" && name != "generated") problem(value, "unknown CXFMT configuration field: " + std::string(name));
        }
        auto strings = [&](const toml::node* node, std::vector<std::string>& destination, const char* name) {
            if (!node) return;
            const auto array = node->as_array();
            if (!array) { problem(*node, std::string(name) + " must be an array of strings"); return; }
            for (const auto& item : *array) {
                if (const auto text = item.value<std::string>()) {
                    if (text->empty() || text->find_first_of("\r\n") != std::string::npos || text->find('\0') != std::string::npos) problem(item, std::string(name) + " entries must be nonempty single-line strings");
                    else destination.push_back(*text);
                } else problem(item, std::string(name) + " entries must be strings");
            }
        };
        strings(config.get("exclude"), output.exclude, "exclude");
        if (const auto node = config.get("generated")) {
            if (const auto value = node->value<bool>()) output.include_generated = *value;
            else problem(*node, "generated must be boolean");
        }
        if (const auto node = config.get("style")) {
            const auto table = node->as_table();
            if (!table) { problem(*node, "style must be a table"); return output; }
            std::set<std::string> names;
            for (const auto& [key, value] : *table) {
                std::string name(key.str());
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
                auto integer = [&](unsigned& destination, unsigned minimum, unsigned maximum) {
                    const auto number = value.value<std::int64_t>();
                    if (!number || *number < minimum || *number > maximum) problem(value, name + " is outside its supported integer range");
                    else destination = static_cast<unsigned>(*number);
                };
                auto boolean = [&](bool& destination) {
                    if (const auto flag = value.value<bool>()) destination = *flag;
                    else problem(value, name + " must be boolean");
                };
                if (name == "indent-width") integer(output.style.indent_width, 1, 16);
                else if (name == "continuation-indent") integer(output.style.continuation_indent, 0, 32);
                else if (name == "column-limit") {
                    const auto number = value.value<std::int64_t>();
                    if (number && *number == 0) output.style.column_limit = 0;
                    else integer(output.style.column_limit, 20, 1000);
                }
                else if (name == "maximum-blank-lines") integer(output.style.maximum_blank_lines, 0, 4);
                else if (name == "use-tabs") boolean(output.style.use_tabs);
                else if (name == "break-blocks") boolean(output.style.break_blocks);
                else if (name == "brace-style") {
                    const auto text=value.value<std::string>();
                    if(!text || (*text!="preserve" && *text!="attach" && *text!="allman")) problem(value,"brace-style must be preserve, attach or allman");
                    else output.style.brace_style=*text=="allman"?BraceStyle::allman:*text=="attach"?BraceStyle::attach:BraceStyle::preserve;
                }
                else if (name == "final-newline") boolean(output.style.final_newline);
                else if (name == "preserve-uppercase-macros") boolean(output.style.preserve_uppercase_macros);
                else if (name == "macros") strings(&value, output.style.macros, "macros");
                else if (name == "newline") {
                    const auto text = value.value<std::string>();
                    if (!text || (*text != "preserve" && *text != "lf" && *text != "crlf")) problem(value, "newline must be preserve, lf or crlf");
                    else output.style.newline = *text == "lf" ? Newline::lf : *text == "crlf" ? Newline::crlf : Newline::preserve;
                } else if (name == "include-order") {
                    const auto order = value.value<std::string>();
                    if (!order || (*order != "preserve" && *order != "sort")) problem(value, "include-order must be preserve or explicit sort");
                    else output.style.sort_includes = *order == "sort";
                } else problem(value, "unknown CXFMT style field: " + name);
            }
        }
    } catch (const toml::parse_error& error) { output.ok = false; output.diagnostics.push_back(parse_error(source, error)); }
    return output;
}
} // namespace cx::fmt
