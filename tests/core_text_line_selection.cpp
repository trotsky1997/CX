// SPDX-License-Identifier: Apache-2.0
#include <cx/core.hpp>

#include <array>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

namespace {

void require(bool condition, const char *expr, int line) {
    if (!condition) {
        std::cerr << "core_text_line_selection test failed at line " << line << ": " << expr
                  << '\n';
        std::exit(1);
    }
}

#define CX_TEST_REQUIRE(cond) require((cond), #cond, __LINE__)

cx::TextLineMap make_map(std::string_view sv) {
    auto view = cx::TextView::check(sv);
    CX_TEST_REQUIRE(view.has_value());
    auto map = cx::TextLineMap::create(*view);
    CX_TEST_REQUIRE(map.has_value());
    return std::move(*map);
}

void test_empty_input() {
    const auto map = make_map("");
    CX_TEST_REQUIRE(map.line_count() == 1);

    const auto sel_all = cx::TextLineSelection::select_lines(map, cx::LineIndexRange{0, 1});
    CX_TEST_REQUIRE(sel_all.has_value());
    CX_TEST_REQUIRE(sel_all->line_count() == 1);
    const auto line0 = sel_all->line_at(0);
    CX_TEST_REQUIRE(line0.has_value());
    CX_TEST_REQUIRE(line0->line == 0);
    CX_TEST_REQUIRE((line0->content_bytes == cx::TextByteRange{0, 0}));
    CX_TEST_REQUIRE((line0->full_bytes == cx::TextByteRange{0, 0}));
    CX_TEST_REQUIRE(line0->utf16_length == 0);
    CX_TEST_REQUIRE(line0->terminator == cx::LineTerminator::none);
    CX_TEST_REQUIRE(line0->text.empty());

    for (auto policy :
         {cx::NewlinePolicy::preserve, cx::NewlinePolicy::lf, cx::NewlinePolicy::crlf}) {
        const auto joined = sel_all->join(policy);
        CX_TEST_REQUIRE(joined.has_value());
        CX_TEST_REQUIRE(joined->empty());
    }

    const auto empty_at_end =
        cx::TextLineSelection::select_lines(map, cx::LineIndexRange{1, 1});
    CX_TEST_REQUIRE(empty_at_end.has_value());
    CX_TEST_REQUIRE(empty_at_end->empty());

    const auto ext = cx::extract_range(map, cx::TextByteRange{0, 0});
    CX_TEST_REQUIRE(ext.has_value());
    CX_TEST_REQUIRE(ext->text.empty());
    CX_TEST_REQUIRE((ext->positions == cx::TextSourceRange{{0, 0}, {0, 0}}));
}

void test_crlf_lone_cr_and_eof_selection_and_join() {
    const std::string_view input = "alpha\r\nbeta\ngamma\rdelta\r\n";
    const auto map = make_map(input);
    CX_TEST_REQUIRE(map.line_count() == 4);

    const auto sel = cx::TextLineSelection::select_lines(map, cx::LineIndexRange{0, 4});
    CX_TEST_REQUIRE(sel.has_value());
    CX_TEST_REQUIRE(sel->line_count() == 4);

    const auto l0 = sel->line_at(0);
    const auto l1 = sel->line_at(1);
    const auto l2 = sel->line_at(2);
    const auto l3 = sel->line_at(3);
    CX_TEST_REQUIRE(l0.has_value() && l1.has_value() && l2.has_value() && l3.has_value());

    CX_TEST_REQUIRE(l0->text.utf8() == "alpha");
    CX_TEST_REQUIRE(l0->terminator == cx::LineTerminator::crlf);
    CX_TEST_REQUIRE((l0->content_bytes == cx::TextByteRange{0, 5}));
    CX_TEST_REQUIRE((l0->full_bytes == cx::TextByteRange{0, 7}));

    CX_TEST_REQUIRE(l1->text.utf8() == "beta");
    CX_TEST_REQUIRE(l1->terminator == cx::LineTerminator::lf);
    CX_TEST_REQUIRE((l1->content_bytes == cx::TextByteRange{7, 11}));
    CX_TEST_REQUIRE((l1->full_bytes == cx::TextByteRange{7, 12}));

    CX_TEST_REQUIRE(l2->text.utf8() == "gamma\rdelta");
    CX_TEST_REQUIRE(l2->terminator == cx::LineTerminator::crlf);
    CX_TEST_REQUIRE(l2->utf16_length == 11);

    CX_TEST_REQUIRE(l3->text.utf8() == "");
    CX_TEST_REQUIRE(l3->terminator == cx::LineTerminator::none);
    CX_TEST_REQUIRE((l3->content_bytes == cx::TextByteRange{input.size(), input.size()}));
    CX_TEST_REQUIRE((l3->full_bytes == cx::TextByteRange{input.size(), input.size()}));

    const auto preserved = sel->join(cx::NewlinePolicy::preserve);
    CX_TEST_REQUIRE(preserved.has_value());
    CX_TEST_REQUIRE(preserved->utf8() == input);

    const auto lf_joined = cx::join_lines(map, cx::LineIndexRange{0, 3}, cx::NewlinePolicy::lf);
    CX_TEST_REQUIRE(lf_joined.has_value());
    CX_TEST_REQUIRE(lf_joined->utf8() == "alpha\nbeta\ngamma\rdelta");

    const auto crlf_joined =
        cx::join_lines(map, cx::LineIndexRange{0, 3}, cx::NewlinePolicy::crlf);
    CX_TEST_REQUIRE(crlf_joined.has_value());
    CX_TEST_REQUIRE(crlf_joined->utf8() == "alpha\r\nbeta\r\ngamma\rdelta");

    const auto single_joined =
        cx::join_lines(map, cx::LineIndexRange{1, 2}, cx::NewlinePolicy::crlf);
    CX_TEST_REQUIRE(single_joined.has_value());
    CX_TEST_REQUIRE(single_joined->utf8() == "beta");
}

void test_non_contiguous_and_reordered_lines() {
    const auto map = make_map("one\r\ntwo\nthree");
    const std::array<std::size_t, 3> order{2, 0, 2};

    const auto joined_preserve =
        cx::join_lines(map, std::span<const std::size_t>{order}, cx::NewlinePolicy::preserve);
    CX_TEST_REQUIRE(joined_preserve.has_value());
    // Line 2 has no source terminator (EOF), so preserve uses LF before line 0;
    // line 0 has CRLF, which is preserved before line 2.
    CX_TEST_REQUIRE(joined_preserve->utf8() == "three\none\r\nthree");

    const auto joined_crlf =
        cx::join_lines(map, std::span<const std::size_t>{order}, cx::NewlinePolicy::crlf);
    CX_TEST_REQUIRE(joined_crlf.has_value());
    CX_TEST_REQUIRE(joined_crlf->utf8() == "three\r\none\r\nthree");

    const auto empty_span =
        cx::join_lines(map, std::span<const std::size_t>{}, cx::NewlinePolicy::lf);
    CX_TEST_REQUIRE(empty_span.has_value());
    CX_TEST_REQUIRE(empty_span->empty());
}

void test_utf8_utf16_and_range_extraction() {
    // 'a' (1B, 1u16), U+1F600 (4B, 2u16), 'b' (1B, 1u16), CRLF (2B), U+00E9 (2B, 1u16)
    const std::string input = "a\xF0\x9F\x98\x80" "b\r\n\xC3\xA9";
    const auto map = make_map(input);
    CX_TEST_REQUIRE(map.line_count() == 2);

    const auto sel = cx::TextLineSelection::select_lines(map, cx::LineIndexRange{0, 2});
    CX_TEST_REQUIRE(sel.has_value());
    CX_TEST_REQUIRE(sel->line_at(0)->utf16_length == 4);
    CX_TEST_REQUIRE(sel->line_at(1)->utf16_length == 1);

    // Extract emoji + 'b' + CRLF + 'e-acute' via UTF-16 SourcePositions.
    const auto by_pos = cx::extract_range(
        map, cx::TextSourceRange{cx::SourcePosition{0, 1}, cx::SourcePosition{1, 1}});
    CX_TEST_REQUIRE(by_pos.has_value());
    CX_TEST_REQUIRE((by_pos->bytes == cx::TextByteRange{1, input.size()}));
    CX_TEST_REQUIRE(by_pos->text.utf8() == input.substr(1));

    // Exact CRLF terminator slice [6, 8) maps to {0, 4} .. {1, 0}.
    const auto crlf_only = cx::extract_range(map, cx::TextByteRange{6, 8});
    CX_TEST_REQUIRE(crlf_only.has_value());
    CX_TEST_REQUIRE(crlf_only->text.utf8() == "\r\n");
    CX_TEST_REQUIRE((crlf_only->positions ==
                     cx::TextSourceRange{cx::SourcePosition{0, 4}, cx::SourcePosition{1, 0}}));

    const auto roundtrip_src = cx::resolve_source_range(map, cx::TextByteRange{1, 5});
    CX_TEST_REQUIRE(roundtrip_src.has_value());
    CX_TEST_REQUIRE((roundtrip_src.value() ==
                     cx::TextSourceRange{cx::SourcePosition{0, 1}, cx::SourcePosition{0, 3}}));

    const auto roundtrip_bytes = cx::resolve_byte_range(map, *roundtrip_src);
    CX_TEST_REQUIRE(roundtrip_bytes.has_value());
    CX_TEST_REQUIRE((*roundtrip_bytes == cx::TextByteRange{1, 5}));
}

void test_range_to_line_selection_policies() {
    const auto map = make_map("first\r\nsecond\nthird");

    const auto excl = cx::TextLineSelection::select_for_source_range(
        map, cx::TextSourceRange{{0, 0}, {1, 0}},
        cx::LineRangePolicy::exclusive_trailing_column_zero);
    CX_TEST_REQUIRE(excl.has_value());
    CX_TEST_REQUIRE(excl->line_count() == 1);
    CX_TEST_REQUIRE(excl->line_at(0)->text.utf8() == "first");

    const auto incl = cx::TextLineSelection::select_for_source_range(
        map, cx::TextSourceRange{{0, 0}, {1, 0}}, cx::LineRangePolicy::inclusive_end_line);
    CX_TEST_REQUIRE(incl.has_value());
    CX_TEST_REQUIRE(incl->line_count() == 2);
    CX_TEST_REQUIRE(incl->line_at(1)->text.utf8() == "second");

    const auto empty_on_line1 =
        cx::TextLineSelection::select_for_byte_range(map, cx::TextByteRange{7, 7});
    CX_TEST_REQUIRE(empty_on_line1.has_value());
    CX_TEST_REQUIRE(empty_on_line1->line_count() == 1);
    CX_TEST_REQUIRE(empty_on_line1->line_at(0)->line == 1);
}

void test_embedded_nul_and_owned_lifetime() {
    const std::string raw("ab\0cd\r\nef\0", 11);
    cx::Text extracted;
    cx::Text joined;
    {
        const auto map = make_map(raw);
        auto ext = cx::extract_text(map, cx::TextByteRange{2, 9});
        CX_TEST_REQUIRE(ext.has_value());
        extracted = std::move(*ext);

        auto sel = cx::TextLineSelection::select_lines(map, cx::LineIndexRange{0, 2});
        CX_TEST_REQUIRE(sel.has_value());
        auto j = sel->join(cx::NewlinePolicy::lf);
        CX_TEST_REQUIRE(j.has_value());
        joined = std::move(*j);
    }
    CX_TEST_REQUIRE(extracted.utf8() == std::string_view("\0cd\r\nef", 7));
    CX_TEST_REQUIRE(joined.utf8() == std::string_view("ab\0cd\nef\0", 10));
}

void test_structured_errors() {
    const std::string input = "a\xF0\x9F\x98\x80" "b\r\n\xC3\xA9";
    const auto map = make_map(input);

    // Mid-UTF-8 scalar on line 0 and line 1.
    const auto mid_utf8_0 = cx::extract_range(map, cx::TextByteRange{2, 5});
    CX_TEST_REQUIRE(!mid_utf8_0.has_value());
    CX_TEST_REQUIRE(mid_utf8_0.error().code == cx::TextLineSelectionErrorCode::invalid_utf8_boundary);
    CX_TEST_REQUIRE(mid_utf8_0.error().offset == 2);
    CX_TEST_REQUIRE(mid_utf8_0.error().line == 0);

    const auto mid_utf8_1 = cx::extract_range(map, cx::TextByteRange{8, 9});
    CX_TEST_REQUIRE(!mid_utf8_1.has_value());
    CX_TEST_REQUIRE(mid_utf8_1.error().code == cx::TextLineSelectionErrorCode::invalid_utf8_boundary);
    CX_TEST_REQUIRE(mid_utf8_1.error().offset == 9);
    CX_TEST_REQUIRE(mid_utf8_1.error().line == 1);

    // Inside CRLF (between \r at 6 and \n at 7).
    const auto inside_crlf = cx::extract_range(map, cx::TextByteRange{0, 7});
    CX_TEST_REQUIRE(!inside_crlf.has_value());
    CX_TEST_REQUIRE(inside_crlf.error().code == cx::TextLineSelectionErrorCode::inside_crlf);
    CX_TEST_REQUIRE(inside_crlf.error().offset == 7);
    CX_TEST_REQUIRE(inside_crlf.error().line == 0);

    // Byte offset past EOF.
    const auto byte_oor = cx::extract_range(map, cx::TextByteRange{0, input.size() + 1});
    CX_TEST_REQUIRE(!byte_oor.has_value());
    CX_TEST_REQUIRE(byte_oor.error().code == cx::TextLineSelectionErrorCode::offset_out_of_range);
    CX_TEST_REQUIRE(byte_oor.error().offset == input.size() + 1);

    // Inside surrogate pair in UTF-16 coordinates.
    const auto surrogate = cx::extract_range(
        map, cx::TextSourceRange{cx::SourcePosition{0, 2}, cx::SourcePosition{0, 3}});
    CX_TEST_REQUIRE(!surrogate.has_value());
    CX_TEST_REQUIRE(surrogate.error().code == cx::TextLineSelectionErrorCode::inside_surrogate_pair);
    CX_TEST_REQUIRE(surrogate.error().offset == 2);
    CX_TEST_REQUIRE(surrogate.error().line == 0);

    // Column out of range.
    const auto col_oor = cx::extract_range(
        map, cx::TextSourceRange{cx::SourcePosition{1, 0}, cx::SourcePosition{1, 2}});
    CX_TEST_REQUIRE(!col_oor.has_value());
    CX_TEST_REQUIRE(col_oor.error().code == cx::TextLineSelectionErrorCode::column_out_of_range);
    CX_TEST_REQUIRE(col_oor.error().offset == 2);
    CX_TEST_REQUIRE(col_oor.error().line == 1);

    // Line out of range.
    const auto line_oor =
        cx::TextLineSelection::select_lines(map, cx::LineIndexRange{0, 3});
    CX_TEST_REQUIRE(!line_oor.has_value());
    CX_TEST_REQUIRE(line_oor.error().code == cx::TextLineSelectionErrorCode::line_out_of_range);
    CX_TEST_REQUIRE(line_oor.error().offset == 3);

    // Inverted ranges.
    const auto rev_bytes = cx::extract_range(map, cx::TextByteRange{5, 1});
    CX_TEST_REQUIRE(!rev_bytes.has_value());
    CX_TEST_REQUIRE(rev_bytes.error().code == cx::TextLineSelectionErrorCode::invalid_range);

    const auto rev_pos = cx::extract_range(
        map, cx::TextSourceRange{cx::SourcePosition{1, 0}, cx::SourcePosition{0, 4}});
    CX_TEST_REQUIRE(!rev_pos.has_value());
    CX_TEST_REQUIRE(rev_pos.error().code == cx::TextLineSelectionErrorCode::invalid_range);

    const auto rev_lines =
        cx::TextLineSelection::select_lines(map, cx::LineIndexRange{2, 1});
    CX_TEST_REQUIRE(!rev_lines.has_value());
    CX_TEST_REQUIRE(rev_lines.error().code == cx::TextLineSelectionErrorCode::invalid_range);

    // Invalid policy.
    const auto bad_policy = cx::join_lines(
        map, cx::LineIndexRange{0, 2}, static_cast<cx::NewlinePolicy>(99));
    CX_TEST_REQUIRE(!bad_policy.has_value());
    CX_TEST_REQUIRE(bad_policy.error().code == cx::TextLineSelectionErrorCode::invalid_newline_policy);
}

} // namespace

int main() {
    test_empty_input();
    test_crlf_lone_cr_and_eof_selection_and_join();
    test_non_contiguous_and_reordered_lines();
    test_utf8_utf16_and_range_extraction();
    test_range_to_line_selection_policies();
    test_embedded_nul_and_owned_lifetime();
    test_structured_errors();
    return 0;
}
