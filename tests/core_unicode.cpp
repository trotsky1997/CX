// SPDX-License-Identifier: Apache-2.0

#include <cassert>
#include <string>

#include <iostream>
#ifdef CX_CORE_MODULE_SIDE
import cx.core;
#else
#include <cx/core.hpp>
#endif

int main() {
    auto text = cx::text_from_utf16(u"A\0\U0001F600Z");
    assert(text && text->byte_size() == 7 && text->code_points() == 4);
    auto view = text->view();
    assert(view);
    auto end = cx::codepoint_to_byte_offset(*view, 4);
    assert(end && *end == 7);
    auto interior = cx::utf16_to_byte_offset(*view, 3);
    assert(!interior && interior.error().kind() == cx::UnicodeErrorCode::invalid_boundary);
    auto emoji_interior = cx::utf16_to_byte_offset(*view, 3);
    assert(!emoji_interior);
    assert(cx::utf16_to_byte_offset(*view, 4) == 6);
    for (std::size_t byte : {3u,4u,5u}) {
        auto scalar = cx::byte_to_codepoint_index(*view, byte);
        auto utf16 = cx::byte_to_utf16_offset(*view, byte);
        assert(!scalar && scalar.error().offset() == byte);
        assert(!utf16 && utf16.error().kind() == cx::UnicodeErrorCode::invalid_boundary);
    }
    auto utf32 = cx::text_from_utf32(U"A\0\U0001F600Z");
    assert(utf32 && utf32->utf8() == text->utf8());
    const char16_t bad_suffix[]{u'A', 0, 0xD800, 0};
    assert(!cx::text_from_utf16(bad_suffix));
    const char32_t bad32[]{U'A', 0, 0x110000, 0};
    assert(!cx::text_from_utf32(bad32));
    std::size_t count=0, last=0;
    for (auto scalar : cx::scalars(*view)) { ++count; last += scalar.byte_size; }
    assert(count == 4 && last == 7);
    auto round16 = cx::to_utf16(*view);
    assert(round16 && round16->size() == 5 && (*round16)[1] == 0);
    std::cout << "TRACE Unicode scalar count=" << count << " byte count=" << last
              << " UTF16 units=" << round16->size() << " invalid interior=3,4,5\n";
    auto invalid16 = cx::text_from_utf16(std::u16string{u'A', 0xD800});
    assert(!invalid16 && invalid16.error().kind() == cx::UnicodeErrorCode::invalid_encoding && invalid16.error().offset() == 1);
    auto invalid32 = cx::text_from_utf32(std::u32string{U'A', 0x110000});
    assert(!invalid32 && invalid32.error().offset() == 1);
    auto empty = cx::text_from_utf32(U"");
    assert(empty && empty->empty());
    auto empty_view = empty->view();
    assert(empty_view && cx::codepoint_to_byte_offset(*empty_view, 0) == 0);
}
