// SPDX-License-Identifier: Apache-2.0
#include "cx/core/text_lines.hpp"

#include <cassert>
#include <cstddef>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

namespace {

cx::TextLineIndex make_index(std::string_view bytes) {
    auto text = cx::TextView::check(bytes);
    assert(text);
    return cx::TextLineIndex(*text);
}

template <class T>
void expect_error(const cx::Result<T, cx::TextLineError> &result,
                  cx::TextLineErrorCode kind, cx::TextLineCoordinate coordinate,
                  std::size_t value, std::size_t line) {
    assert(!result);
    const cx::TextLineError expected{kind, coordinate, value, line};
    assert(result.error() == expected);
}

void expect_position(const cx::TextLineIndex &index, std::size_t offset,
                     std::size_t line, std::size_t bytes, std::size_t utf16) {
    const auto position = index.position_at(offset);
    assert(position);
    const cx::TextLinePosition expected{line, bytes, utf16};
    assert(*position == expected);
    const auto from_bytes = index.offset_at_byte(line, bytes);
    const auto from_utf16 = index.offset_at_utf16(line, utf16);
    assert(from_bytes && *from_bytes == offset);
    assert(from_utf16 && *from_utf16 == offset);
}

void test_empty() {
    const auto index = make_index("");
    assert(index.byte_size() == 0);
    assert(index.line_count() == 1);
    const cx::TextLineRange empty{0, 0, 0};
    assert(index.line_range(0) && *index.line_range(0) == empty);
    assert(index.line_text(0) && index.line_text(0)->empty());
    expect_position(index, 0, 0, 0, 0);
    expect_error(index.position_at(1), cx::TextLineErrorCode::offset_out_of_range,
                 cx::TextLineCoordinate::byte_offset, 1, 0);
    expect_error(index.offset_at_byte(0, 1), cx::TextLineErrorCode::column_out_of_range,
                 cx::TextLineCoordinate::byte_column, 1, 0);
    expect_error(index.offset_at_utf16(0, 1), cx::TextLineErrorCode::column_out_of_range,
                 cx::TextLineCoordinate::utf16_column, 1, 0);
    expect_error(index.line_range(1), cx::TextLineErrorCode::line_out_of_range,
                 cx::TextLineCoordinate::line, 1, 1);
}

void test_line_endings() {
    const auto index = make_index("a\r\n\nB\rC\n");
    assert(index.line_count() == 4);
    const cx::TextLineRange ranges[] = {{0, 1, 3}, {3, 3, 4}, {4, 7, 8}, {8, 8, 8}};
    for (std::size_t line = 0; line < 4; ++line) {
        const auto range = index.line_range(line);
        assert(range && *range == ranges[line]);
    }
    assert(index.line_text(2) && *index.line_text(2) == "B\rC");
    assert(index.line_text(3) && index.line_text(3)->empty());
    expect_position(index, 0, 0, 0, 0);
    expect_position(index, 1, 0, 1, 1);
    expect_error(index.position_at(2), cx::TextLineErrorCode::inside_crlf,
                 cx::TextLineCoordinate::byte_offset, 2, 0);
    expect_position(index, 3, 1, 0, 0);
    expect_position(index, 4, 2, 0, 0);
    expect_position(index, 5, 2, 1, 1);
    expect_position(index, 6, 2, 2, 2);
    expect_position(index, 7, 2, 3, 3);
    expect_position(index, 8, 3, 0, 0);
    expect_error(index.offset_at_byte(0, 2), cx::TextLineErrorCode::column_out_of_range,
                 cx::TextLineCoordinate::byte_column, 2, 0);
    expect_error(index.offset_at_utf16(0, 2), cx::TextLineErrorCode::column_out_of_range,
                 cx::TextLineCoordinate::utf16_column, 2, 0);

    const auto bare = make_index("x\r");
    assert(bare.line_count() == 1);
    assert(bare.line_text(0) && *bare.line_text(0) == "x\r");
    expect_position(bare, 2, 0, 2, 2);
    const auto terminal = make_index("\r\n");
    assert(terminal.line_count() == 2);
    expect_position(terminal, 0, 0, 0, 0);
    expect_position(terminal, 2, 1, 0, 0);
}

void test_unicode() {
    // A, U+00E9, U+1F600, U+4E2D, NUL, LF, Z.
    const std::string bytes("A\xC3\xA9\xF0\x9F\x98\x80\xE4\xB8\xAD\0\nZ", 13);
    const auto index = make_index(bytes);
    assert(index.utf8() == bytes);
    assert(index.line_count() == 2);
    expect_position(index, 0, 0, 0, 0);
    expect_position(index, 1, 0, 1, 1);
    expect_position(index, 3, 0, 3, 2);
    expect_position(index, 7, 0, 7, 4);
    expect_position(index, 10, 0, 10, 5);
    expect_position(index, 11, 0, 11, 6);
    expect_position(index, 12, 1, 0, 0);
    expect_position(index, 13, 1, 1, 1);
    for (const std::size_t offset : {std::size_t{2}, std::size_t{4}, std::size_t{5},
                                     std::size_t{6}, std::size_t{8}, std::size_t{9}}) {
        expect_error(index.position_at(offset), cx::TextLineErrorCode::invalid_utf8_boundary,
                     cx::TextLineCoordinate::byte_offset, offset, 0);
        expect_error(index.offset_at_byte(0, offset), cx::TextLineErrorCode::invalid_utf8_boundary,
                     cx::TextLineCoordinate::byte_column, offset, 0);
    }
    expect_error(index.offset_at_utf16(0, 3), cx::TextLineErrorCode::inside_surrogate_pair,
                 cx::TextLineCoordinate::utf16_column, 3, 0);
    expect_error(index.offset_at_utf16(0, 7), cx::TextLineErrorCode::column_out_of_range,
                 cx::TextLineCoordinate::utf16_column, 7, 0);
    expect_error(index.offset_at_byte(0, 12), cx::TextLineErrorCode::column_out_of_range,
                 cx::TextLineCoordinate::byte_column, 12, 0);
}

void test_invalid_coordinates() {
    const auto index = make_index("abc\n");
    constexpr auto huge = std::numeric_limits<std::size_t>::max();
    expect_error(index.position_at(huge), cx::TextLineErrorCode::offset_out_of_range,
                 cx::TextLineCoordinate::byte_offset, huge, 0);
    expect_error(index.offset_at_byte(0, huge), cx::TextLineErrorCode::column_out_of_range,
                 cx::TextLineCoordinate::byte_column, huge, 0);
    expect_error(index.offset_at_utf16(1, huge), cx::TextLineErrorCode::column_out_of_range,
                 cx::TextLineCoordinate::utf16_column, huge, 1);
    expect_error(index.offset_at_byte(huge, 0), cx::TextLineErrorCode::line_out_of_range,
                 cx::TextLineCoordinate::line, huge, huge);
    expect_error(index.offset_at_utf16(2, 0), cx::TextLineErrorCode::line_out_of_range,
                 cx::TextLineCoordinate::line, 2, 2);
    expect_error(index.line_text(2), cx::TextLineErrorCode::line_out_of_range,
                 cx::TextLineCoordinate::line, 2, 2);
}

void test_ownership() {
    std::string source = "first\r\nsecond";
    auto checked = cx::TextView::check(source);
    assert(checked);
    cx::TextLineIndex index(*checked);
    source.assign(100, 'x');
    assert(index.utf8() == "first\r\nsecond");
    auto copy = index;
    auto moved = std::move(copy);
    assert(copy.utf8() == index.utf8());
    assert(moved.utf8() == index.utf8());
    index = make_index("other");
    assert(moved.line_text(1) && *moved.line_text(1) == "second");
}

} // namespace

int main() {
    test_empty();
    test_line_endings();
    test_unicode();
    test_invalid_coordinates();
    test_ownership();
}
