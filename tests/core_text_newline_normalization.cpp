// SPDX-License-Identifier: Apache-2.0
#include "cx/core/text_newline_normalization.hpp"

#include <cassert>
#include <cstddef>
#include <limits>
#include <string>
#include <string_view>

namespace {

void check_normalization(std::string_view input, std::string_view expected) {
    auto view = cx::TextView::check(input);
    assert(view);
    auto result = cx::TextNewlineNormalization::create(*view);
    assert(result);
    const auto &normalization = *result;
    assert(normalization.text().utf8() == expected);
    assert(normalization.source_index().utf8() == input);
    assert(normalization.source_byte_size() == input.size());
    assert(normalization.normalized_byte_size() == expected.size());
    const auto end = normalization.source_offset(expected.size());
    assert(end && *end == input.size());
    const auto reverse_end = normalization.normalized_offset(input.size());
    assert(reverse_end && *reverse_end == expected.size());
    for (std::size_t i = 0; i <= expected.size(); ++i) {
        const auto mapped = normalization.source_offset(i);
        const bool continuation = i < expected.size() &&
            (static_cast<unsigned char>(expected[i]) & 0xC0u) == 0x80u;
        if (continuation) {
            assert(!mapped);
            assert((mapped.error() == cx::NewlineOffsetError{
                cx::NewlineOffsetErrorCode::invalid_utf8_boundary, i}));
        } else {
            assert(mapped);
            const auto reverse = normalization.normalized_offset(*mapped);
            assert(reverse && *reverse == i);
        }
    }
    const auto bad = normalization.source_offset(std::numeric_limits<std::size_t>::max());
    assert(!bad && bad.error().code == cx::NewlineOffsetErrorCode::offset_out_of_range);
    const auto bad_source = normalization.normalized_offset(input.size() + 1);
    assert(!bad_source && bad_source.error().code == cx::NewlineOffsetErrorCode::offset_out_of_range);
}

void mixed_newlines() {
    check_normalization("", "");
    check_normalization("a\r\nb\nc\rd\r", "a\nb\nc\nd\n");
    check_normalization("\r\r\n\n\r", "\n\n\n\n");
    check_normalization("\r", "\n");
    check_normalization("a\r\n", "a\n");
    auto view = cx::TextView::check("a\r\nb\nc\rd\r");
    assert(view);
    auto result = cx::TextNewlineNormalization::create(*view);
    assert(result);
    const std::size_t offsets[] = {0, 1, 3, 4, 5, 6, 7, 8, 9};
    for (std::size_t i = 0; i < 9; ++i) {
        auto mapped = result->source_offset(i);
        assert(mapped && *mapped == offsets[i]);
    }
    auto inside = result->normalized_offset(2);
    assert(!inside);
    assert((inside.error() == cx::NewlineOffsetError{cx::NewlineOffsetErrorCode::inside_crlf, 2}));
}

void unicode_and_ownership() {
    // UTF-8 for e-acute, CJK and a supplementary-plane scalar.
    const std::string input = "\xC3\xA9\r\n\xE4\xB8\xAD\r\xF0\x9F\x98\x80\n";
    const std::string expected = "\xC3\xA9\n\xE4\xB8\xAD\n\xF0\x9F\x98\x80\n";
    check_normalization(input, expected);
    auto result = [&]() {
        std::string temporary = input;
        auto view = cx::TextView::check(std::string_view(temporary));
        assert(view);
        return cx::TextNewlineNormalization::create(*view);
    }();
    assert(result);
    assert(result->text().utf8() == expected);
    auto inside = result->normalized_offset(1);
    assert(!inside && inside.error().code == cx::NewlineOffsetErrorCode::invalid_utf8_boundary);
    auto crlf = result->normalized_offset(3);
    assert(!crlf && crlf.error().code == cx::NewlineOffsetErrorCode::inside_crlf);
    auto supplementary = result->source_offset(8);
    assert(!supplementary && supplementary.error().code == cx::NewlineOffsetErrorCode::invalid_utf8_boundary);
    const std::string nul_input("a\0\r\nb", 5);
    const std::string nul_expected("a\0\nb", 4);
    check_normalization(nul_input, nul_expected);
}

} // namespace

int main() {
    mixed_newlines();
    unicode_and_ownership();
}
