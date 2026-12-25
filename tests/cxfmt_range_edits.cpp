// SPDX-License-Identifier: Apache-2.0
#include "../src/cxfmt_range_edits.hpp"

#include <cassert>
#include <string>
#include <stdexcept>

int main() {
    using namespace cx::fmt;

    const std::string positions = "a\xF0\x9F\x98\x80z\r\nnext";
    assert(utf16_offset(positions, Position{1, 1}) == 0);
    assert(utf16_offset(positions, Position{1, 2}) == 1);
    // A position inside the surrogate pair maps to the code point's start.
    assert(utf16_offset(positions, Position{1, 3}) == 1);
    assert(utf16_offset(positions, Position{1, 4}) == 5);
    assert(utf16_offset(positions, Position{1, 5}) == 6);
    assert(utf16_offset(positions, Position{2, 1}) == 8);
    assert(utf16_offset(positions, Position{2, 99}) == positions.size());

    const std::vector<Edit> valid{{{2, 4}, "X"}, {{4, 4}, "Y"}};
    assert(map_offset(0, valid) == 0);
    assert(map_offset(4, valid, Bias::left) == 3);
    assert(map_offset(4, valid, Bias::right) == 4);
    for (const std::vector<Edit>& bad : {
            std::vector<Edit>{{{2, 5}, "X"}, {{4, 6}, "Y"}},
            std::vector<Edit>{{{2, 4}, "X"}, {{7, 6}, "Y"}}}) {
        for (auto bias : {Bias::left, Bias::right}) {
            bool rejected = false;
            try { (void)map_offset(0, bad, bias); }
            catch (const std::invalid_argument&) { rejected = true; }
            assert(rejected);
        }
    }

    Style style;
    const std::string source = "int  value=1;\nint  other=2;\n";
    const auto result = format_range_edits(source, Language::cpp, style,
                                            Utf16Range{Position{2, 5}, Position{2, 10}});
    assert(result.ok);
    assert(result.effective_range.has_value());
    assert(result.effective_range->begin == source.find('\n') + 1);
    assert(result.effective_range->end == source.size());
    std::size_t last_end = 0;
    bool first = true;
    for (const auto& edit : result.edits) {
        assert(edit.range.begin <= edit.range.end);
        assert(edit.range.end <= source.size());
        assert(first || edit.range.begin >= last_end);
        assert(edit.range.begin >= result.effective_range->begin);
        assert(edit.range.end <= result.effective_range->end);
        first = false;
        last_end = edit.range.end;
    }
    assert(apply_edits(source, result.edits) == result.text);
    assert(result.text.substr(0, result.effective_range->begin) == source.substr(0, result.effective_range->begin));

    // A range that already matches the formatter's output is a successful no-op.
    const std::string formatted = result.text;
    const auto noop = format_range_edits(formatted, Language::cpp, style,
                                          Utf16Range{Position{2, 1}, Position{2, 16}});
    assert(noop.ok);
    assert(noop.text == formatted);
    assert(noop.edits.empty());

    const auto reversed = format_range_edits(source, Language::cpp, style,
                                               Utf16Range{Position{2, 10}, Position{2, 5}});
    assert(!reversed.ok);
    assert(reversed.text == source);
    assert(reversed.edits.empty());

    for (const auto request : {
            Utf16Range{Position{2, 100}, Position{2, 99}},
            Utf16Range{Position{99, 1}, Position{98, 1}}}) {
        const auto collapsed = format_range_edits(source, Language::cpp, style, request);
        assert(!collapsed.ok && collapsed.text == source && collapsed.edits.empty());
        assert(collapsed.diagnostics.front().code == "range.invalid");
    }
    const auto forward = format_range_edits(source, Language::cpp, style,
                                           Utf16Range{Position{2, 99}, Position{2, 100}});
    assert(forward.ok);
}
