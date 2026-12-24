#include "../support/cx/gpui/font_metrics.hpp"

#include <cassert>
#include <string_view>

using namespace cx::gpui;

int main() {
    const FontMetrics metrics{8, 2, 1, 4};
    auto layout = measure_font_text("ab cd", metrics, 12, 0,
        [](char32_t c) { return c == U' ' ? 2.0f : 5.0f; });
    assert(layout.runs.size() == 2);
    assert(layout.runs[0].width == 12);
    assert(layout.runs[0].height == 11);
    assert(layout.runs[0].byte_begin == 0 && layout.runs[0].byte_end == 3);
    assert(font_hit_test(layout, 0, 0).byte_offset == 0);
    assert(font_hit_test(layout, 0, 12).byte_offset == 3);

    const std::string_view utf8 = "A\xC3\xA9";
    auto unicode = measure_font_text(utf8, metrics, 0, 0,
        [](char32_t c) { return c == U'A' ? 3.0f : 7.0f; });
    assert(unicode.runs.size() == 1 && unicode.runs[0].glyphs.size() == 2);
    assert(unicode.runs[0].glyphs[1].byte_begin == 1 && unicode.runs[0].glyphs[1].byte_end == 3);
    assert(unicode.runs[0].width == 10);

    auto limited = measure_font_text("one\ntwo\nthree", metrics, 0, 2,
        [](char32_t) { return 1.0f; });
    assert(limited.runs.size() == 2 && limited.truncated);
}
