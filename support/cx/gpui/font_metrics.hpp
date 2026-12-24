#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <string_view>
#include <vector>

namespace cx::gpui {

// A deliberately small text layout model, not a shaping engine. Advances come
// from the caller. Clusters are Unicode scalars except that combining marks,
// variation selectors, and ZWJ-linked scalars are kept with the preceding base
// for caret/hit testing; this subset does not implement full UAX #29 graphemes,
// bidi, ligatures, kerning, or script shaping.
struct FontMetrics {
    float ascent{};
    float descent{};
    float line_gap{};
    float space_advance{};
};

struct FontGlyph {
    char32_t scalar{};
    std::size_t byte_begin{};
    std::size_t byte_end{};
    float advance{};
};

struct FontCaret {
    std::size_t byte_offset{};
    float x{};
};

struct FontRun {
    std::size_t byte_begin{};
    std::size_t byte_end{};
    float x{};
    float y{};
    float width{};
    float height{};
    std::vector<FontGlyph> glyphs;
    std::vector<FontCaret> carets;
};

struct FontHit {
    std::size_t byte_offset{};
    std::size_t run{};
};

struct FontLayout {
    std::vector<FontRun> runs;
    float width{};
    float height{};
    bool truncated{};
};

namespace font_metrics_detail {
struct Scalar { char32_t value{}; std::size_t begin{}; std::size_t end{}; };
inline bool continuation(unsigned char c) noexcept { return (c & 0xc0) == 0x80; }
inline Scalar decode(std::string_view s, std::size_t i) noexcept {
    const auto bad = [&] { return Scalar{0xfffd, i, i + 1}; };
    const unsigned char a = static_cast<unsigned char>(s[i]);
    if (a < 0x80) return {a, i, i + 1};
    std::size_t n = a >= 0xc2 && a <= 0xdf ? 2 : a >= 0xe0 && a <= 0xef ? 3 : a >= 0xf0 && a <= 0xf4 ? 4 : 0;
    if (!n || i + n > s.size()) return bad();
    char32_t cp = a & (n == 2 ? 0x1f : n == 3 ? 0x0f : 0x07);
    for (std::size_t j = 1; j < n; ++j) {
        const auto b = static_cast<unsigned char>(s[i + j]);
        if (!continuation(b)) return bad();
        cp = (cp << 6) | (b & 0x3f);
    }
    if ((n == 2 && cp < 0x80) || (n == 3 && cp < 0x800) || (n == 4 && cp < 0x10000) || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return bad();
    return {cp, i, i + n};
}
inline bool extender(char32_t c) noexcept {
    return (c >= 0x0300 && c <= 0x036f) || (c >= 0x1ab0 && c <= 0x1aff) ||
           (c >= 0x1dc0 && c <= 0x1dff) || (c >= 0x20d0 && c <= 0x20ff) ||
           (c >= 0xfe00 && c <= 0xfe0f) || (c >= 0xfe20 && c <= 0xfe2f) ||
           (c >= 0xe0100 && c <= 0xe01ef) || (c >= 0x1f3fb && c <= 0x1f3ff);
}
inline float safe(float x) noexcept { return std::isfinite(x) && x > 0 ? x : 0.0f; }
} // namespace font_metrics_detail

// max_width <= 0 disables soft wrapping; max_lines == 0 means unlimited.
// Newline (LF, CR, CRLF) creates hard lines and is excluded from run byte spans.
// Wrapping prefers the latest space; otherwise it breaks before a scalar. A
// single oversized cluster is retained on its own line. Callback advances that
// are negative or non-finite are treated as zero.
template <typename Advance>
[[nodiscard]] inline FontLayout measure_font_text(std::string_view text, FontMetrics metrics,
                                                   float max_width, std::size_t max_lines,
                                                   Advance advance) {
    using namespace font_metrics_detail;
    FontLayout out;
    const float line_height = safe(metrics.ascent) + safe(metrics.descent) + safe(metrics.line_gap);
    std::vector<Scalar> scalars;
    for (std::size_t i = 0; i < text.size();) { auto s = decode(text, i); scalars.push_back(s); i = s.end; }
    std::vector<float> widths(scalars.size());
    for (std::size_t i = 0; i < scalars.size(); ++i) widths[i] = safe(static_cast<float>(advance(scalars[i].value)));
    auto append = [&](std::size_t first, std::size_t last, std::size_t b, std::size_t e, float w) {
        FontRun r; r.byte_begin = b; r.byte_end = e; r.y = out.height; r.width = w; r.height = line_height;
        r.carets.push_back({b, 0}); float x = 0;
        for (std::size_t i = first; i < last; ++i) {
            r.glyphs.push_back({scalars[i].value, scalars[i].begin, scalars[i].end, widths[i]}); x += widths[i];
            bool joined = extender(scalars[i].value) || (i && scalars[i-1].value == 0x200d);
            if (!joined) r.carets.push_back({scalars[i].end, x});
            else if (!r.carets.empty()) r.carets.back().byte_offset = scalars[i].end;
        }
        if (r.carets.back().byte_offset != e) r.carets.push_back({e, w});
        out.width = std::max(out.width, w); out.height += line_height; out.runs.push_back(std::move(r));
    };
    std::size_t start = 0, i = 0;
    while (i <= scalars.size()) {
        if (i == scalars.size() || scalars[i].value == '\n' || scalars[i].value == '\r') {
            float w = 0; for (std::size_t k = start; k < i; ++k) w += widths[k];
            append(start, i, start < i ? scalars[start].begin : (i < scalars.size() ? scalars[i].begin : text.size()),
                   i > start ? scalars[i-1].end : (i < scalars.size() ? scalars[i].begin : text.size()), w);
            if (out.runs.size() >= max_lines && max_lines) { out.truncated = i < scalars.size() || i + 1 < scalars.size(); break; }
            if (i < scalars.size() && scalars[i].value == '\r' && i + 1 < scalars.size() && scalars[i+1].value == '\n') ++i;
            start = ++i; continue;
        }
        if (max_width > 0 && i > start) {
            float w = 0; for (std::size_t k = start; k <= i; ++k) w += widths[k];
            if (w > max_width) {
                std::size_t end = i, split = i;
                for (std::size_t k = start; k < i; ++k) if (scalars[k].value == ' ') split = k + 1;
                if (split > start) end = split;
                float line = 0; for (std::size_t k = start; k < end; ++k) line += widths[k];
                append(start, end, scalars[start].begin, scalars[end-1].end, line); start = end;
                if (out.runs.size() >= max_lines && max_lines) { out.truncated = true; break; }
                continue;
            }
        }
        ++i;
    }
    return out;
}

[[nodiscard]] inline FontLayout measure_font_text(std::string_view text, FontMetrics metrics,
                                                   float max_width = 0, std::size_t max_lines = 0) {
    return measure_font_text(text, metrics, max_width, max_lines, [metrics](char32_t c) {
        return c == U' ' ? metrics.space_advance : metrics.space_advance;
    });
}

[[nodiscard]] inline FontHit font_hit_test(const FontLayout& layout, std::size_t run, float x) noexcept {
    if (layout.runs.empty()) return {};
    run = std::min(run, layout.runs.size() - 1); const auto& r = layout.runs[run];
    if (r.carets.empty()) return {r.byte_begin, run};
    std::size_t best = 0; float distance = std::numeric_limits<float>::infinity();
    for (std::size_t i = 0; i < r.carets.size(); ++i) {
        float d = std::fabs(x - r.carets[i].x); if (d < distance) { distance = d; best = i; }
    }
    return {r.carets[best].byte_offset, run};
}

} // namespace cx::gpui
