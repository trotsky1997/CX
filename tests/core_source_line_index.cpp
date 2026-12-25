// SPDX-License-Identifier: Apache-2.0

#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

#include <iostream>
#ifdef CX_CORE_MODULE_SIDE
import cx.core;
#else
#include <cx/core.hpp>
#endif

namespace {

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); \
        std::abort(); \
    } \
} while (false)

using namespace cx;
using Code = SourceLineErrorCode;
using Op = SourceLineOperation;

TextView checked(std::string_view text) {
    auto result = TextView::check(text);
    CHECK(result.has_value());
    return *result;
}

template <class T>
void check_error(const Result<T, SourceLineError> &result, Code code, Op op, std::size_t offset) {
    CHECK(!result.has_value());
    CHECK(result.error().kind() == code);
    CHECK(result.error().operation_id() == op);
    CHECK(result.error().offset() == offset);
}

template <class Index>
void check_position(const Index &index, std::size_t byte, std::size_t line, std::size_t character) {
    auto position = index.position_at(byte);
    CHECK(position.has_value());
    CHECK(position->line == line);
    CHECK(position->character == character);
    auto back = index.byte_at(*position);
    CHECK(back.has_value());
    CHECK(*back == byte);
}

template <class Index>
void check_mixed(const Index &index) {
    // A, e-acute, supplementary scalar, CRLF, empty LF line, lone CR, NUL, LF.
    CHECK(index.byte_size() == 14);
    CHECK(index.line_count() == 4);
    CHECK(index.line_text(0)->utf8() == std::string_view("A\xc3\xa9\xf0\x9f\x98\x80", 7));
    CHECK(index.line_text(1)->empty());
    CHECK(index.line_text(2)->utf8() == std::string_view("x\r\0y", 4));
    CHECK(index.line_text(3)->empty());
    check_position(index, 0, 0, 0);
    check_position(index, 1, 0, 1);
    check_position(index, 3, 0, 2);
    check_position(index, 7, 0, 4);
    check_position(index, 9, 1, 0);
    check_position(index, 10, 2, 0);
    check_position(index, 11, 2, 1);
    check_position(index, 12, 2, 2);
    check_position(index, 13, 2, 3);
    check_position(index, 14, 2, 4);
}

void test_mixed() {
    const std::string text("A\xc3\xa9\xf0\x9f\x98\x80\r\n\nx\r\0y\n", 15);
    // Include the final LF in the indexed text.
    SourceLineIndexView borrowed(checked(text));
    SourceLineIndex owned(checked(text));
    for (const auto byte : {std::size_t{2}, std::size_t{4}, std::size_t{5}, std::size_t{6}, std::size_t{8}}) {
        check_error(borrowed.position_at(byte), Code::invalid_boundary, Op::byte_to_position, byte);
        check_error(owned.position_at(byte), Code::invalid_boundary, Op::byte_to_position, byte);
    }
    CHECK(borrowed.byte_size() == 15);
    CHECK(owned.byte_size() == 15);
    CHECK(borrowed.line_count() == 4);
    CHECK(owned.line_count() == 4);
    CHECK(borrowed.line_text(0)->utf8() == std::string_view(text.data(), 7));
    CHECK(borrowed.line_text(1)->empty());
    CHECK(borrowed.line_text(2)->utf8() == std::string_view("x\r\0y", 4));
    CHECK(borrowed.line_text(3)->empty());
    check_position(borrowed, 0, 0, 0);
    check_position(borrowed, 1, 0, 1);
    check_position(borrowed, 3, 0, 2);
    check_position(borrowed, 7, 0, 4);
    check_position(borrowed, 9, 1, 0);
    check_position(borrowed, 10, 2, 0);
    check_position(borrowed, 11, 2, 1);
    check_position(borrowed, 12, 2, 2);
    check_position(borrowed, 13, 2, 3);
    check_position(borrowed, 14, 2, 4);
    check_position(borrowed, 15, 3, 0);
    check_position(owned, 15, 3, 0);
    check_position(owned, 7, 0, 4);
    check_error(owned.byte_at({0, 3}), Code::invalid_boundary, Op::position_to_byte, 3);
    check_error(owned.byte_at({0, 5}), Code::out_of_range, Op::position_to_byte, 5);
    check_error(owned.byte_at({1, 1}), Code::out_of_range, Op::position_to_byte, 1);
    check_error(owned.byte_at({4, 0}), Code::out_of_range, Op::position_to_byte, 4);
    check_error(owned.line_text(4), Code::out_of_range, Op::line_text, 4);
    check_error(owned.position_at(16), Code::out_of_range, Op::byte_to_position, 16);
    const auto max = std::numeric_limits<std::size_t>::max();
    check_error(owned.position_at(max), Code::out_of_range, Op::byte_to_position, max);
    check_error(owned.byte_at({0, max}), Code::out_of_range, Op::position_to_byte, max);
}

void test_lines() {
    SourceLineIndex empty;
    CHECK(empty.line_count() == 1);
    CHECK(empty.line_text(0)->empty());
    check_position(empty, 0, 0, 0);
    auto index = SourceLineIndex::from_utf8("\r\n\n\r\r\n\r");
    CHECK(index.has_value());
    CHECK(index->line_count() == 4);
    CHECK(index->line_text(0)->empty());
    CHECK(index->line_text(1)->empty());
    CHECK(index->line_text(2)->utf8() == "\r");
    CHECK(index->line_text(3)->utf8() == "\r");
    check_position(*index, 0, 0, 0);
    check_error(index->position_at(1), Code::invalid_boundary, Op::byte_to_position, 1);
    check_position(*index, 2, 1, 0);
    check_position(*index, 3, 2, 0);
    check_position(*index, 4, 2, 1);
    check_error(index->position_at(5), Code::invalid_boundary, Op::byte_to_position, 5);
    check_position(*index, 6, 3, 0);
    check_position(*index, 7, 3, 1);
    auto plain = SourceLineIndex::from_utf8("abc");
    CHECK(plain.has_value());
    CHECK(plain->line_count() == 1);
    check_position(*plain, 3, 0, 3);
    auto final = SourceLineIndex::from_utf8("\n");
    CHECK(final.has_value());
    CHECK(final->line_count() == 2);
    check_position(*final, 0, 0, 0);
    check_position(*final, 1, 1, 0);
}

void test_updates() {
    std::string storage = "a\xc3\xa9\r\nb";
    SourceLineIndexView borrowed(checked(storage));
    SourceLineIndex owned(checked(storage));
    auto updated = borrowed.updated(1, 3, checked("\xf0\x9f\x98\x80\n"));
    CHECK(updated.has_value());
    CHECK(updated->text().utf8() == "a\xf0\x9f\x98\x80\n\r\nb");
    CHECK(updated->line_count() == 3);
    check_position(*updated, 5, 0, 3);
    check_position(*updated, 6, 1, 0);
    check_position(*updated, 8, 2, 0);
    CHECK(owned.text().utf8() == storage);
    auto split = owned.updated(4, 4, checked("X"));
    CHECK(split.has_value());
    CHECK(split->text().utf8() == "a\xc3\xa9\rX\nb");
    check_position(*split, 5, 0, 4);
    check_position(*split, 6, 1, 0);
    check_position(*split, 7, 1, 1);
    check_error(owned.updated(2, 3, checked("")), Code::invalid_boundary, Op::update, 2);
    check_error(owned.updated(1, 2, checked("")), Code::invalid_boundary, Op::update, 2);
    check_error(owned.updated(3, 1, checked("")), Code::out_of_range, Op::update, 1);
    check_error(owned.updated(0, 7, checked("")), Code::out_of_range, Op::update, 7);
    auto erased = owned.updated(0, owned.byte_size(), checked(""));
    CHECK(erased.has_value());
    CHECK(erased->line_count() == 1);
    CHECK(erased->byte_size() == 0);
    storage.assign("changed");
    CHECK(owned.text().utf8() == "a\xc3\xa9\r\nb");
    CHECK(updated->text().utf8() == "a\xf0\x9f\x98\x80\n\r\nb");
    SourceLineIndex copied = owned;
    SourceLineIndex moved = std::move(copied);
    CHECK(copied.line_count() == 1);
    CHECK(copied.byte_size() == 0);
    check_position(moved, 5, 1, 0);
    copied = moved;
    moved = SourceLineIndex();
    CHECK(copied.text().utf8() == "a\xc3\xa9\r\nb");
    check_position(copied, 6, 1, 1);
}

void test_invalid_utf8() {
    check_error(SourceLineIndex::from_utf8(std::string_view("a\xc0\xaf", 3)),
                Code::invalid_utf8, Op::create, 1);
    check_error(SourceLineIndex::from_utf8(std::string_view("\xed\xa0\x80", 3)),
                Code::invalid_utf8, Op::create, 0);
    check_error(SourceLineIndex::from_utf8(std::string_view("x\xf0\x9f", 3)),
                Code::invalid_utf8, Op::create, 1);
}

} // namespace

int main() {
    test_mixed();
    test_lines();
    test_updates();
    test_invalid_utf8();
    std::string transient = "x\xF0\x9F\x98\x80\r\ny";
    SourceLineIndex index(checked(transient));
    transient.assign("deleted");
    auto at = index.position_at(5);
    CHECK(at && at->line == 0 && at->character == 3);
    CHECK(index.byte_at(*at) == 5);
    std::cout << "TRACE owning line index changed source, byte=5 UTF16=" << at->character << '\n';
}
