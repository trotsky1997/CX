// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_internal.hpp"
#include "cxfmt_cpp2.hpp"
#include "cxfmt_module_imports.hpp"
#include "cxfmt_initializer_layout.hpp"
#include "cxfmt_cpp29_requires_groups.hpp"
#include "cxfmt_cpp_contract_layout.hpp"
#include "cxfmt_preprocessor_layout.hpp"
#include "cxfmt_includes.hpp"
#include "cxfmt_json_layout.hpp"
#include "cxfmt_markdown.hpp"
#include <algorithm>
#include <cctype>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace cx::fmt {
namespace {
bool boundary(std::string_view source, std::size_t offset) {
    return offset <= source.size() && (offset == source.size() ||
        (static_cast<unsigned char>(source[offset]) & 0xc0) != 0x80);
}
std::optional<std::size_t> invalid_utf8(std::string_view source) {
    for (std::size_t i = 0; i < source.size();) {
        const auto ch = static_cast<unsigned char>(source[i]);
        if (ch < 0x80) { if (!ch) return i; ++i; continue; }
        unsigned count = ch >= 0xc2 && ch <= 0xdf ? 2 : ch >= 0xe0 && ch <= 0xef ? 3 : ch >= 0xf0 && ch <= 0xf4 ? 4 : 0;
        if (!count || source.size() - i < count) return i;
        for (unsigned j = 1; j < count; ++j)
            if ((static_cast<unsigned char>(source[i+j]) & 0xc0) != 0x80) return i+j;
        const auto next = static_cast<unsigned char>(source[i+1]);
        if ((ch == 0xe0 && next < 0xa0) || (ch == 0xed && next >= 0xa0) ||
            (ch == 0xf0 && next < 0x90) || (ch == 0xf4 && next >= 0x90)) return i;
        i += count;
    }
    return std::nullopt;
}
std::string selected_newline(std::string_view source, const Style& style) {
    if (style.newline == Newline::lf) return "\n";
    if (style.newline == Newline::crlf) return "\r\n";
    const auto at = source.find('\n');
    return at != std::string_view::npos && at && source[at-1] == '\r' ? "\r\n" : "\n";
}
std::vector<std::string> lines(std::string_view text) {
    std::vector<std::string> result;
    for (std::size_t begin = 0; begin < text.size();) {
        auto end = text.find('\n', begin);
        if (end == std::string_view::npos) end = text.size(); else ++end;
        result.emplace_back(text.substr(begin, end-begin)); begin = end;
    }
    return result;
}
} // namespace

Position position_at(std::string_view source, std::size_t offset) {
    Position result;
    offset = std::min(offset, source.size());
    for (std::size_t i = 0; i < offset; ++i) {
        if (source[i] == '\r') {
            // CRLF is one break. The position between its bytes remains
            // at the preceding line end rather than advancing a column.
            if (i + 1 == source.size() || source[i + 1] != '\n') {
                ++result.line;
                result.column = 1;
            }
        } else if (source[i] == '\n') { ++result.line; result.column = 1; }
        else if ((static_cast<unsigned char>(source[i]) & 0xc0) != 0x80) ++result.column;
    }
    return result;
}
namespace detail {
Diagnostic diagnostic(std::string_view source, std::string code, std::string message,
                      std::size_t begin, std::size_t end) {
    return {std::move(code), std::move(message), {begin, end}, position_at(source, begin), true};
}
std::string indentation(const Style& style, unsigned depth, unsigned continuation) {
    const auto count = depth * style.indent_width + continuation;
    if (!style.use_tabs) return std::string(count, ' ');
    return std::string(count / style.indent_width, '\t') + std::string(count % style.indent_width, ' ');
}
} // namespace detail

std::optional<Language> language_for_path(std::string_view filename) {
    auto at = filename.find_last_of('.');
    if (at == std::string_view::npos) return std::nullopt;
    auto extension = std::string(filename.substr(at));
    if (extension == ".C") return Language::cpp;
    std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (extension == ".c") return Language::c;
    if (extension == ".cpp2" || extension == ".h2") return Language::cpp2;
    if (extension == ".toml") return Language::toml;
    if (extension == ".capnp") return Language::capnp;
    if (extension == ".json") return Language::json;
    if (extension == ".md" || extension == ".markdown") return Language::markdown;
    for (auto value : {".cc", ".cpp", ".cxx", ".c++", ".h", ".hh", ".hpp", ".hxx", ".h++", ".cppm", ".ixx", ".mpp"})
        if (extension == value) return Language::cpp;
    return std::nullopt;
}
std::string_view language_name(Language language) {
    switch (language) {
        case Language::c: return "c";
        case Language::cpp: return "cpp";
        case Language::cpp2: return "cpp2";
        case Language::toml: return "toml";
        case Language::capnp: return "capnp";
        case Language::json: return "json";
        case Language::markdown: return "markdown";
    }
    return "unknown";
}
std::string apply_edits(std::string_view source, const std::vector<Edit>& edits) {
    std::string output;
    std::size_t previous = 0;
    for (const auto& edit : edits) {
        if (edit.range.begin < previous || edit.range.end < edit.range.begin || edit.range.end > source.size() ||
            !boundary(source, edit.range.begin) || !boundary(source, edit.range.end))
            throw std::invalid_argument("CXFMT edits must be ordered, disjoint UTF-8 byte ranges");
        output.append(source.substr(previous, edit.range.begin-previous));
        output += edit.replacement; previous = edit.range.end;
    }
    output.append(source.substr(previous));
    return output;
}
std::size_t map_offset(std::size_t offset, const std::vector<Edit>& edits, Bias bias) {
    // Validate the complete edit set before returning any mapped position.
    // A query before the first edit must not hide a later overlapping range.
    std::size_t old = 0;
    for (const auto& edit : edits) {
        if (edit.range.begin < old || edit.range.end < edit.range.begin)
            throw std::invalid_argument("CXFMT edits must be ordered and disjoint");
        old = edit.range.end;
    }
    old = 0;
    std::size_t mapped = 0;
    const auto add = [](std::size_t a, std::size_t b) {
        if (b > (std::numeric_limits<std::size_t>::max)() - a)
            throw std::overflow_error("CXFMT mapped byte offset is not representable");
        return a + b;
    };
    for (const auto& edit : edits) {
        if (offset < edit.range.begin || (offset == edit.range.begin && bias == Bias::left)) return add(mapped, offset-old);
        mapped = add(mapped, edit.range.begin-old);
        if (offset < edit.range.end) return add(mapped, bias == Bias::right ? edit.replacement.size() : 0);
        mapped = add(mapped, edit.replacement.size()); old = edit.range.end;
    }
    return add(mapped, offset-old);
}
Result format(std::string_view source, Language language, const Style& style, std::optional<ByteRange> range) {
    Result result;
    result.text = source;
    auto error = [&](std::string code, std::string message, std::size_t begin, std::size_t end) {
        result.ok = false;
        result.diagnostics.push_back(detail::diagnostic(source, std::move(code), std::move(message), begin, std::max(begin, end)));
    };
    if (source.size() > 32u*1024*1024) { error("CXFMT001", "source exceeds the 32 MiB formatting limit", 0, 0); return result; }
    if (auto bad = invalid_utf8(source)) { error("CXFMT002", "source must be UTF-8 without NUL", *bad, *bad+1); return result; }
    if (style.indent_width < 1 || style.indent_width > 16 || style.continuation_indent > 32 ||
        (style.column_limit != 0 && (style.column_limit < 20 || style.column_limit > 1000)) || style.maximum_blank_lines > 4) {
        error("CXFMT003", "unsupported indentation, width or blank-line setting", 0, 0); return result;
    }
    if (range) {
        if (range->begin > range->end || range->end > source.size() || !boundary(source, range->begin) || !boundary(source, range->end)) {
            error("CXFMT004", "range must use ordered UTF-8 byte boundaries inside the source", std::min(range->begin, source.size()), std::min(range->end, source.size())); return result;
        }
        auto previous = range->begin ? source.find_last_of("\r\n", range->begin-1) : std::string_view::npos;
        // A byte position between CR and LF still belongs to the preceding
        // physical line, not a zero-length artificial line.
        if (previous != std::string_view::npos && previous + 1 == range->begin && source[previous] == '\r' &&
            range->begin < source.size() && source[range->begin] == '\n') {
            previous = previous ? source.find_last_of("\r\n", previous-1) : std::string_view::npos;
        }
        const auto last = range->end > range->begin ? range->end-1 : range->begin;
        const auto next = source.find_first_of("\r\n", last);
        auto end = next == std::string_view::npos ? source.size() : next+1;
        if (next != std::string_view::npos && source[next] == '\r' &&
            end < source.size() && source[end] == '\n') ++end;
        result.effective_range = ByteRange{previous == std::string_view::npos ? 0 : previous+1, end};
    }
    if (language == Language::markdown) {
        auto markdown = format_markdown(source, style);
        markdown.effective_range = result.effective_range;
        if (!markdown.ok) { markdown.text = source; markdown.edits.clear(); return markdown; }
        if (result.effective_range) {
            const auto bounds = *result.effective_range;
            std::erase_if(markdown.edits, [&](const auto& edit) { return edit.range.begin < bounds.begin || edit.range.end > bounds.end; });
            markdown.text = apply_edits(source, markdown.edits);
        }
        return markdown;
    }
    const auto newline = selected_newline(source, style);
    auto layout = language == Language::toml ? detail::layout_toml(source, style, newline)
        : language == Language::capnp ? detail::layout_capnp(source, style, newline)
        : language == Language::json ? detail::layout_json(source, style, newline)
        : language == Language::cpp2 ? detail::layout_cpp2(source,style,newline)
        : detail::layout_cpp(source, language, style, newline);
    if(language==Language::cpp || language==Language::c)detail::layout_initializers(layout,source,style,newline);
    if(language==Language::cpp) {
        detail::format_module_import_gaps(layout,source,style,newline);
        detail::layout_cpp29_requires_groups(layout,source,style,newline);
        detail::layout_cpp_contracts(layout,source,style,newline);
    }
    result.diagnostics = std::move(layout.document.diagnostics);
    if (std::any_of(result.diagnostics.begin(), result.diagnostics.end(), [](const auto& value) { return value.error; })) {
        result.ok = false; return result;
    }
    if (layout.gaps.size() != layout.document.tokens.size()+1) {
        error("CXFMT005", "formatter frontend did not produce a complete source layout", 0, 0); return result;
    }
    std::size_t begin = 0;
    for (std::size_t i = 0; i < layout.gaps.size(); ++i) {
        const auto end = i == layout.document.tokens.size() ? source.size() : layout.document.tokens[i].begin;
        auto old_gap = source.substr(begin, end-begin);
        std::string_view replacement = layout.gaps[i];
        std::size_t prefix = 0;
        while (prefix < old_gap.size() && prefix < replacement.size() && old_gap[prefix] == replacement[prefix]) ++prefix;
        std::size_t suffix = 0;
        while (suffix < old_gap.size()-prefix && suffix < replacement.size()-prefix &&
               old_gap[old_gap.size()-1-suffix] == replacement[replacement.size()-1-suffix]) ++suffix;
        if (prefix + suffix != old_gap.size() || prefix + suffix != replacement.size()) {
            Edit edit{{begin+prefix, end-suffix}, std::string(replacement.substr(prefix, replacement.size()-prefix-suffix))};
            if (!result.effective_range || (edit.range.begin >= result.effective_range->begin && edit.range.end <= result.effective_range->end &&
                (edit.range.begin != result.effective_range->end || edit.range.begin == source.size())))
                result.edits.push_back(std::move(edit));
        }
        if (i < layout.document.tokens.size()) begin = layout.document.tokens[i].end;
    }
    result.text = apply_edits(source, result.edits);
    std::optional<ByteRange> formatted_range;
    if (result.effective_range) formatted_range = ByteRange{
        map_offset(result.effective_range->begin, result.edits, Bias::left),
        map_offset(result.effective_range->end, result.edits, Bias::right)};
    bool postprocessed = false;
    if (style.sort_includes && (language == Language::c || language == Language::cpp || language == Language::cpp2)) {
        auto sorting = plan_include_sort(result.text, formatted_range);
        if (!sorting.edits.empty()) {
            if (formatted_range) formatted_range = ByteRange{
                map_offset(formatted_range->begin, sorting.edits, Bias::left),
                map_offset(formatted_range->end, sorting.edits, Bias::right)};
            result.text = apply_edits(result.text, sorting.edits);
            postprocessed = true;
        }
    }
    if (language == Language::c || language == Language::cpp) {
        auto directives = plan_preprocessor_layout(result.text, language, style, formatted_range);
        if (formatted_range && formatted_range->end != result.text.size()) {
            // The expanded formatting range is half-open. An indentation
            // insertion at its end would modify the next unselected line.
            std::erase_if(directives, [&](const Edit& edit) {
                return edit.range.begin == formatted_range->end;
            });
        }
        if (!directives.empty()) {
            result.text = apply_edits(result.text, directives);
            postprocessed = true;
        }
    }
    if (postprocessed) {
        std::size_t prefix = 0, suffix = 0;
        while (prefix < source.size() && prefix < result.text.size() && source[prefix] == result.text[prefix]) ++prefix;
        while (prefix && (!boundary(source,prefix) || !boundary(result.text,prefix))) --prefix;
        while (suffix < source.size()-prefix && suffix < result.text.size()-prefix &&
               source[source.size()-1-suffix] == result.text[result.text.size()-1-suffix]) ++suffix;
        while (suffix && (!boundary(source,source.size()-suffix) || !boundary(result.text,result.text.size()-suffix))) --suffix;
        result.edits.clear();
        if (result.text != source)
            result.edits.push_back({{prefix,source.size()-suffix},
                result.text.substr(prefix,result.text.size()-prefix-suffix)});
    }
    return result;
}
bool matches_path(std::string_view value, std::string_view pattern) {
    // Glob matching is deliberately about paths, not regular expressions.
    std::size_t i = 0, j = 0, star = std::string_view::npos, retry = 0;
    bool recursive = false;
    while (i < value.size()) {
        if (j < pattern.size() && (pattern[j] == '?' ? value[i] != '/' : pattern[j] == value[i])) { ++i; ++j; }
        else if (j < pattern.size() && pattern[j] == '*') {
            star = j++; recursive = j < pattern.size() && pattern[j] == '*'; if (recursive) ++j;
            retry = i;
            if (recursive && j < pattern.size() && pattern[j] == '/' && (j+1 == pattern.size() || matches_path(value.substr(i), pattern.substr(j+1)))) {
                if (matches_path(value.substr(i), pattern.substr(j+1))) return true;
            }
        } else if (star != std::string_view::npos && retry < value.size() && (recursive || value[retry] != '/')) {
            i = ++retry; j = star+1+(recursive ? 1 : 0);
        } else return false;
    }
    while (j < pattern.size() && pattern[j] == '*') ++j;
    return j == pattern.size();
}
std::string unified_diff(std::string_view before, std::string_view after, std::string_view filename) {
    if (before == after) return {};
    const auto a = lines(before), b = lines(after);
    std::size_t first = 0, tail = 0;
    while (first < a.size() && first < b.size() && a[first] == b[first]) ++first;
    while (tail < a.size()-first && tail < b.size()-first && a[a.size()-1-tail] == b[b.size()-1-tail]) ++tail;
    const auto begin = first > 3 ? first-3 : 0;
    const auto a_end = std::min(a.size(), a.size()-tail+3), b_end = std::min(b.size(), b.size()-tail+3);
    std::ostringstream out;
    out << "--- a/" << filename << "\n+++ b/" << filename << "\n@@ -" << (a_end == begin ? begin : begin+1) << ',' << a_end-begin << " +" << (b_end == begin ? begin : begin+1) << ',' << b_end-begin << " @@\n";
    auto emit = [&](char marker, const std::string& line) {
        out << marker << line;
        if (!line.ends_with('\n')) out << "\n\\ No newline at end of file\n";
    };
    for (auto i = begin; i < first; ++i) emit(' ', a[i]);
    for (auto i = first; i < a.size()-tail; ++i) emit('-', a[i]);
    for (auto i = first; i < b.size()-tail; ++i) emit('+', b[i]);
    for (auto i = a.size()-tail; i < a_end; ++i) emit(' ', a[i]);
    return out.str();
}
} // namespace cx::fmt
