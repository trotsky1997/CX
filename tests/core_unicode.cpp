// SPDX-License-Identifier: Apache-2.0
#include "cx/core/unicode.hpp"

#include <cassert>
#include <string>

int main() {
    auto text = cx::text_from_utf16(u"A\0\U0001F600Z");
    assert(text && text->byte_size() == 7 && text->code_points() == 4);
    auto view = text->view();
    assert(view);
    auto end = cx::codepoint_to_byte_offset(*view, 4);
    assert(end && *end == 7);
    auto interior = cx::utf16_to_byte_offset(*view, 3);
    assert(interior && *interior == 5);
    auto emoji_interior = cx::utf16_to_byte_offset(*view, 3);
    assert(emoji_interior);
    auto invalid16 = cx::text_from_utf16(std::u16string{u'A', 0xD800});
    assert(!invalid16 && invalid16.error().kind() == cx::UnicodeErrorCode::invalid_encoding && invalid16.error().offset() == 1);
    auto invalid32 = cx::text_from_utf32(std::u32string{U'A', 0x110000});
    assert(!invalid32 && invalid32.error().offset() == 1);
    auto empty = cx::text_from_utf32(U"");
    assert(empty && empty->empty());
    auto empty_view = empty->view();
    assert(empty_view && cx::codepoint_to_byte_offset(*empty_view, 0) == 0);
}
