// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_markdown.hpp"
#include <algorithm>
#include "cxfmt_ascii.hpp"
#include "cxfmt_owned_view.hpp"
#include <string>
#include <vector>
#include <utility>

namespace cx::fmt {
namespace {
struct Fence { std::size_t open_begin, body_begin, body_end, close_end; char marker; std::size_t marker_count; std::string language; };
std::string trim_lower(std::string_view s) {
    while (!s.empty() && detail::formatter_ascii_space(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && detail::formatter_ascii_space(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    std::string out = detail::own_format_bytes(s);
    for (char& c : out) c = static_cast<char>(detail::formatter_ascii_fold_lower(static_cast<unsigned char>(c)));
    return out;
}
bool line_end(std::string_view s, std::size_t p) { return p == s.size() || s[p] == '\r' || s[p] == '\n'; }
std::size_t after_line(std::string_view s, std::size_t p) {
    while (p < s.size() && s[p] != '\r' && s[p] != '\n') ++p;
    if (p < s.size() && s[p] == '\r') ++p;
    if (p < s.size() && s[p] == '\n') ++p;
    return p;
}
}
Result format_markdown(std::string_view source, const Style& style) {
    Result out; out.text = detail::own_format_bytes(source);
    std::vector<Fence> fences;
    std::size_t p = 0;
    while (p < source.size()) {
        const std::size_t lb = p, le = after_line(source, p);
        std::size_t q = p;
        while (q < le && (source[q] == ' ' || source[q] == '\t')) ++q;
        if (q - p <= 3 && q < le && (source[q] == '`' || source[q] == '~')) {
            const char marker = source[q]; std::size_t n = 0;
            while (q + n < le && source[q + n] == marker) ++n;
            if (n >= 3) {
                std::size_t info_end = q + n;
                while (info_end < le && source[info_end] != '\r' && source[info_end] != '\n') ++info_end;
                std::string language = trim_lower(source.substr(q + n, info_end - q - n));
                std::size_t body = le, scan = body, close_b = source.size(), close_e = source.size();
                while (scan < source.size()) {
                    std::size_t z = scan; while (z < source.size() && (source[z] == ' ' || source[z] == '\t')) ++z;
                    std::size_t count = 0; while (z + count < source.size() && source[z + count] == marker) ++count;
                    std::size_t end = after_line(source, scan);
                    auto suffix = z + count;
                    while (suffix < source.size() && (source[suffix] == ' ' || source[suffix] == '\t')) ++suffix;
                    if (z - scan <= 3 && count >= n && line_end(source, suffix)) { close_b = scan; close_e = end; break; }
                    scan = end;
                }
                if (close_b != source.size()) { fences.push_back({lb, body, close_b, close_e, marker, n, language}); p = close_e; continue; }
                // An unclosed opener owns the remaining document. Do not
                // reinterpret apparent nested fences as separate editable blocks.
                break;
            }
        }
        p = le;
    }
    for (const Fence& f : fences) {
        Language lang; bool supported = true;
        if (f.language == "c") lang = Language::c;
        else if (f.language == "cpp" || f.language == "c++") lang = Language::cpp;
        else if (f.language == "cpp2") lang = Language::cpp2;
        else if (f.language == "toml") lang = Language::toml;
        else if (f.language == "json") lang = Language::json;
        else if (f.language == "capnp") lang = Language::capnp;
        else supported = false;
        if (!supported) {
            Diagnostic d; d.code = "markdown.unsupported_fence"; d.message = "Unsupported fenced code language: " + (f.language.empty() ? std::string("(unspecified)") : f.language); d.range = {f.open_begin, f.close_end}; d.position = position_at(source, f.open_begin); d.error = false; out.diagnostics.push_back(std::move(d)); continue;
        }
        if (f.body_begin == f.body_end) continue;
        auto body_style = style;
        // A closing fence must stay on its own line even when a caller disables
        // the final newline for ordinary standalone source files.
        body_style.final_newline = true;
        auto r = format(source.substr(f.body_begin, f.body_end - f.body_begin), lang, body_style);
        for (auto d : r.diagnostics) { d.range.begin += f.body_begin; d.range.end += f.body_begin; d.position = position_at(source, d.range.begin); out.diagnostics.push_back(std::move(d)); }
        if (!r.ok) out.ok = false;
        if (detail::borrow_format_bytes(r.text) != source.substr(f.body_begin, f.body_end - f.body_begin))
            out.edits.push_back({{f.body_begin, f.body_end}, std::move(r.text)});
    }
    // A failed code body makes the document-level preview non-applicable.
    // Preserve all diagnostics, but return the original document and no edits.
    if (!out.ok) {
        out.edits.clear();
        return out;
    }
    out.text = apply_edits(source, out.edits);
    return out;
}
} // namespace cx::fmt
