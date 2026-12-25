// SPDX-License-Identifier: Apache-2.0
#include <cx/core/incremental_utf8_text.hpp>
#include <cx/core/owned_text.hpp>
#include <cx/core/source_line_index.hpp>
#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>

#include <cstddef>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace {

cx::Bytes bytes(std::string_view input) {
    return std::as_bytes(std::span(input.data(), input.size()));
}

CX_TEST("core_text", "owned_utf8_preserves_bytes") {
    std::string input("A\0\xC3\xA9\xF0\x9F\x98\x80", 8);
    auto from_string = cx::Text::from_utf8(std::string_view(input));
    auto from_bytes = cx::Text::from_utf8(bytes(input));
    CX_REQUIRE(from_string);
    CX_REQUIRE(from_bytes);
    CX_CHECK(*from_string == *from_bytes);
    CX_CHECK(from_string->byte_size() == 8);
    CX_CHECK(from_string->code_points() == 4);
    input.assign("changed");
    CX_CHECK(from_string->utf8() == std::string_view("A\0\xC3\xA9\xF0\x9F\x98\x80", 8));
    auto view = from_string->view();
    CX_REQUIRE(view);
    CX_CHECK(view->utf8() == from_string->utf8());
}

CX_TEST("core_text", "owned_copy_and_move") {
    auto original = cx::Text::from_utf8("hello\xC3\xA9");
    CX_REQUIRE(original);
    cx::Text copy = *original;
    cx::Text moved = std::move(*original);
    CX_CHECK(original->empty());
    CX_CHECK(copy == moved);
    *original = std::move(moved);
    CX_CHECK(moved.empty());
    CX_CHECK(*original == copy);
    copy = cx::Text{};
    CX_CHECK(copy.empty());
    CX_CHECK(original->utf8() == "hello\xC3\xA9");
}

CX_TEST("core_text", "rejects_invalid_owned_utf8") {
    const std::string_view invalid[] = {
        "x\x80", "x\xC0\xAF", "x\xED\xA0\x80", "x\xF4\x90\x80\x80", "x\xE2\x82"
    };
    for (auto input : invalid) {
        auto a = cx::Text::from_utf8(input);
        auto b = cx::Text::from_utf8(bytes(input));
        CX_REQUIRE(!a);
        CX_REQUIRE(!b);
        CX_CHECK(a.error().byte_offset() == 1);
        CX_CHECK(b.error().byte_offset() == 1);
    }
}

CX_TEST("core_text", "streaming_all_split_points") {
    const std::string input = "A\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80Z";
    for (std::size_t split = 0; split <= input.size(); ++split) {
        cx::IncrementalUtf8Text stream;
        auto first = stream.feed(bytes(std::string_view(input).substr(0, split)));
        CX_REQUIRE(first);
        auto second = stream.feed(bytes(std::string_view(input).substr(split)));
        CX_REQUIRE(second);
        CX_CHECK(std::string(first->utf8()) + std::string(second->utf8()) == input);
        CX_REQUIRE(stream.finish());
        CX_REQUIRE(stream.finish());
        auto after = stream.feed(bytes(""));
        CX_REQUIRE(!after);
        CX_CHECK(after.error().code == cx::Utf8StreamErrorCode::closed);
        CX_CHECK(after.error().offset == input.size());
    }
}

CX_TEST("core_text", "streaming_bytewise_emits_complete_scalars") {
    cx::IncrementalUtf8Text stream;
    const std::string input = "\xF0\x9F\x98\x80";
    for (std::size_t i = 0; i < input.size(); ++i) {
        auto chunk = stream.feed(bytes(std::string_view(input).substr(i, 1)));
        CX_REQUIRE(chunk);
        if (i + 1 < input.size()) {
            CX_CHECK(chunk->empty());
        } else {
            CX_CHECK(chunk->utf8() == input);
        }
    }
    CX_REQUIRE(stream.finish());
}

CX_TEST("core_text", "streaming_errors_are_sticky") {
    cx::IncrementalUtf8Text stream;
    auto first = stream.feed(bytes("ab\xE2"));
    CX_REQUIRE(first);
    CX_CHECK(first->utf8() == "ab");
    auto bad = stream.feed(bytes("X"));
    CX_REQUIRE(!bad);
    CX_CHECK(bad.error().code == cx::Utf8StreamErrorCode::invalid_sequence);
    CX_CHECK(bad.error().offset == 2);
    auto finish = stream.finish();
    CX_REQUIRE(!finish);
    CX_CHECK(finish.error().code == bad.error().code);
    auto retry = stream.feed(bytes("ok"));
    CX_REQUIRE(!retry);
    CX_CHECK(retry.error().offset == 2);

    cx::IncrementalUtf8Text truncated;
    CX_REQUIRE(truncated.feed(bytes("x\xF0\x9F")));
    auto end = truncated.finish();
    CX_REQUIRE(!end);
    CX_CHECK(end.error().code == cx::Utf8StreamErrorCode::truncated);
    CX_CHECK(end.error().offset == 1);
}

CX_TEST("core_text", "streaming_rejects_invalid_scalars_and_limits") {
    const std::string_view invalid[] = {"\x80", "\xC0\xAF", "\xED\xA0\x80", "\xF4\x90\x80\x80"};
    for (auto input : invalid) {
        cx::IncrementalUtf8Text stream;
        auto result = stream.feed(bytes(input));
        CX_REQUIRE(!result);
        CX_CHECK(result.error().code == cx::Utf8StreamErrorCode::invalid_sequence);
        CX_CHECK(result.error().offset == 0);
    }
    cx::IncrementalUtf8Text limited(3);
    CX_REQUIRE(limited.feed(bytes("A\xC3")));
    auto fits = limited.feed(bytes("\xA9"));
    CX_REQUIRE(fits);
    CX_CHECK(fits->utf8() == "\xC3\xA9");
    auto overflow = limited.feed(bytes("Z"));
    CX_REQUIRE(!overflow);
    CX_CHECK(overflow.error().code == cx::Utf8StreamErrorCode::output_limit);
    CX_CHECK(overflow.error().offset == 3);
}

CX_TEST("core_text", "source_positions_and_lines") {
    // Bytes 0..7 contain A, e-acute, and a supplementary scalar.
    const std::string input = "A\xC3\xA9\xF0\x9F\x98\x80\r\nB\n";
    auto index = cx::SourceLineIndex::from_utf8(input);
    CX_REQUIRE(index);
    CX_CHECK(index->line_count() == 3);
    CX_CHECK(index->byte_size() == 11);
    struct Mapping { std::size_t byte; cx::SourcePosition position; };
    const Mapping mappings[] = {
        {0, {0, 0}}, {1, {0, 1}}, {3, {0, 2}}, {7, {0, 4}},
        {9, {1, 0}}, {10, {1, 1}}, {11, {2, 0}}
    };
    for (const auto& mapping : mappings) {
        auto position = index->position_at(mapping.byte);
        CX_REQUIRE(position);
        CX_CHECK(*position == mapping.position);
        auto offset = index->byte_at(mapping.position);
        CX_REQUIRE(offset);
        CX_CHECK(*offset == mapping.byte);
    }
    auto line0 = index->line_text(0);
    auto line1 = index->line_text(1);
    auto line2 = index->line_text(2);
    CX_REQUIRE(line0);
    CX_REQUIRE(line1);
    CX_REQUIRE(line2);
    CX_CHECK(line0->utf8() == "A\xC3\xA9\xF0\x9F\x98\x80");
    CX_CHECK(line1->utf8() == "B");
    CX_CHECK(line2->utf8().empty());
}

CX_TEST("core_text", "source_position_errors") {
    auto index = cx::SourceLineIndex::from_utf8("A\xF0\x9F\x98\x80\r\n");
    CX_REQUIRE(index);
    for (std::size_t offset : {std::size_t{2}, std::size_t{6}}) {
        auto result = index->position_at(offset);
        CX_REQUIRE(!result);
        CX_CHECK(result.error().kind() == cx::SourceLineErrorCode::invalid_boundary);
        CX_CHECK(result.error().operation_id() == cx::SourceLineOperation::byte_to_position);
        CX_CHECK(result.error().offset() == offset);
    }
    auto surrogate = index->byte_at({0, 2});
    CX_REQUIRE(!surrogate);
    CX_CHECK(surrogate.error().kind() == cx::SourceLineErrorCode::invalid_boundary);
    auto column = index->byte_at({0, 4});
    CX_REQUIRE(!column);
    CX_CHECK(column.error().kind() == cx::SourceLineErrorCode::out_of_range);
    auto line = index->line_text(2);
    CX_REQUIRE(!line);
    CX_CHECK(line.error().operation_id() == cx::SourceLineOperation::line_text);
    auto beyond = index->position_at(8);
    CX_REQUIRE(!beyond);
    CX_CHECK(beyond.error().kind() == cx::SourceLineErrorCode::out_of_range);
    auto invalid = cx::SourceLineIndex::from_utf8("a\x80");
    CX_REQUIRE(!invalid);
    CX_CHECK(invalid.error().kind() == cx::SourceLineErrorCode::invalid_utf8);
    CX_CHECK(invalid.error().offset() == 1);
}

CX_TEST("core_text", "source_updates_and_borrowed_index") {
    auto text = cx::Text::from_utf8("a\xC3\xA9\r\nb");
    auto replacement = cx::Text::from_utf8("X\nY");
    CX_REQUIRE(text);
    CX_REQUIRE(replacement);
    auto view = text->view();
    auto repl = replacement->view();
    CX_REQUIRE(view);
    CX_REQUIRE(repl);
    cx::SourceLineIndexView borrowed(*view);
    CX_CHECK(borrowed.line_count() == 2);
    auto updated = borrowed.updated(1, 3, *repl);
    CX_REQUIRE(updated);
    CX_CHECK(updated->text().utf8() == "aX\nY\r\nb");
    CX_CHECK(updated->line_count() == 3);
    CX_CHECK(borrowed.text().utf8() == text->utf8());
    auto invalid = borrowed.updated(2, 3, *repl);
    CX_REQUIRE(!invalid);
    CX_CHECK(invalid.error().kind() == cx::SourceLineErrorCode::invalid_boundary);
    CX_CHECK(invalid.error().operation_id() == cx::SourceLineOperation::update);
    auto reversed = updated->updated(3, 1, *repl);
    CX_REQUIRE(!reversed);
    CX_CHECK(reversed.error().kind() == cx::SourceLineErrorCode::out_of_range);
    auto split_crlf = updated->updated(5, 6, *repl);
    CX_REQUIRE(split_crlf);
    CX_CHECK(split_crlf->text().utf8() == "aX\nY\rX\nYb");
    CX_CHECK(split_crlf->line_count() == 3);
}

CX_TEST("core_text", "empty_and_lone_cr_lines") {
    cx::SourceLineIndex empty;
    CX_CHECK(empty.line_count() == 1);
    auto zero = empty.position_at(0);
    CX_REQUIRE(zero);
    const cx::SourcePosition origin{0, 0};
    CX_CHECK(*zero == origin);
    auto index = cx::SourceLineIndex::from_utf8("a\rb\n");
    CX_REQUIRE(index);
    CX_CHECK(index->line_count() == 2);
    auto line = index->line_text(0);
    CX_REQUIRE(line);
    CX_CHECK(line->utf8() == "a\rb");
    cx::SourceLineIndex copy = *index;
    cx::SourceLineIndex moved = std::move(copy);
    CX_CHECK(copy.line_count() == 1);
    CX_CHECK(copy.byte_size() == 0);
    CX_CHECK(moved.text().utf8() == "a\rb\n");
}

} // namespace

int main(int argc, char** argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
