// SPDX-License-Identifier: Apache-2.0
#include <cx/core.hpp>

#include <cassert>
#include <string_view>

using namespace cx;

int main() {
    auto input = Text::from_utf8("a\r\n😀x\n");
    assert(input);
    auto view = input->view();
    assert(view);
    auto map = TextLineMap::create(*view);
    assert(map);

    assert(map->line_count() == 3);
    assert(map->line_text(0)->utf8() == "a");
    assert(map->line_text(1)->utf8() == "😀x");
    assert(map->line_text(2)->utf8().empty());

    assert((map->position_at(0).value() == SourcePosition{0, 0}));
    assert((map->position_at(1).value() == SourcePosition{0, 1}));
    assert((map->position_at(3).value() == SourcePosition{1, 0}));
    assert((map->position_at(7).value() == SourcePosition{1, 2}));
    assert((map->position_at(8).value() == SourcePosition{1, 3}));
    assert((map->position_at(9).value() == SourcePosition{2, 0}));

    // The supplementary scalar occupies two UTF-16 units and four UTF-8 bytes.
    assert(map->byte_at({1, 0}).value() == 3);
    assert(map->byte_at({1, 2}).value() == 7);
    auto split_pair = map->byte_at({1, 1});
    assert(!split_pair && split_pair.error().kind() == SourceLineErrorCode::invalid_boundary);
    auto split_utf8 = map->position_at(4);
    assert(!split_utf8 && split_utf8.error().kind() == SourceLineErrorCode::invalid_boundary);
    auto crlf_middle = map->position_at(2);
    assert(!crlf_middle && crlf_middle.error().kind() == SourceLineErrorCode::invalid_boundary);

    auto selected = map->range_text(3, 7);
    assert(selected && selected->utf8() == "😀");
    auto cr = map->range_text(1, 2);
    assert(cr && cr->utf8() == "\r");
    auto split_range = map->range_text(4, 7);
    assert(!split_range && split_range.error().kind() == SourceLineErrorCode::invalid_boundary);

    auto replacement = Text::from_utf8("z\r\nq");
    assert(replacement);
    auto replacement_view = replacement->view();
    assert(replacement_view);
    auto edited = map->replace(0, 1, *replacement_view);
    assert(edited);
    assert(edited->utf8() == "z\r\nq\r\n😀x\n");
    assert(edited->line_count() == 4);
    assert(map->utf8() == "a\r\n😀x\n"); // The prior owner remains intact.

    auto empty = Text::from_utf8(""); assert(empty);
    auto empty_view = empty->view(); assert(empty_view);
    auto erased = edited->replace(0, 6, *empty_view);
    assert(erased);
    assert(erased->utf8() == "😀x\n");

    auto invalid = TextView::check(std::string_view("\xF0\x9F", 2));
    assert(!invalid); // Malformed UTF-8 never reaches the map as text.
}
