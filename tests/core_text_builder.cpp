// SPDX-License-Identifier: Apache-2.0
#include "cx/core/text_builder.hpp"

#include <array>
#include <cassert>
#include <string_view>

namespace {

cx::TextView text_view(std::string_view bytes) {
    auto checked = cx::TextView::check(bytes);
    assert(checked);
    return *checked;
}

void test_append_and_finish() {
    cx::TextBuilder builder(32);
    assert(builder.append(text_view("A\0B")));
    assert(builder.append(U'€'));
    assert(builder.append(U'😀'));
    auto result = builder.finish();
    assert(result);
    assert(result->utf8() == std::string_view("A\0B€😀", 9));
    assert(builder.byte_size() == 9);
}

void test_repeat_and_join() {
    cx::TextBuilder repeated(16);
    assert(repeated.append_repeat(U'λ', 3));
    auto repeated_text = repeated.finish();
    assert(repeated_text && repeated_text->utf8() == "λλλ");

    const std::array items{text_view("one"), text_view(""), text_view("three")};
    cx::TextBuilder joined(32);
    assert(joined.append_join(items, text_view("/")));
    auto joined_text = joined.finish();
    assert(joined_text && joined_text->utf8() == "one//three");

    cx::TextBuilder none(0);
    assert(none.append_join({}, text_view("separator")));
    assert(none.empty());
}

void test_limit_retry_and_take() {
    cx::TextBuilder builder(4);
    assert(builder.append(text_view("ab")));
    auto too_large = builder.append(text_view("€"));
    assert(!too_large && too_large.error() == cx::TextBuilderError::output_limit);
    assert(builder.byte_size() == 2);
    assert(builder.append(text_view("cd")));

    auto taken = builder.take();
    assert(taken && taken->utf8() == "abcd");
    assert(builder.empty());
    assert(builder.append(U'\0'));
    auto retry = builder.finish();
    assert(retry && retry->utf8() == std::string_view("\0", 1));
}

void test_invalid_scalar_is_non_mutating() {
    cx::TextBuilder builder(8);
    assert(builder.append(text_view("ok")));
    auto surrogate = builder.append(static_cast<char32_t>(0xD800));
    assert(!surrogate && surrogate.error() == cx::TextBuilderError::invalid_scalar);
    auto out_of_range = builder.append(static_cast<char32_t>(0x110000));
    assert(!out_of_range && out_of_range.error() == cx::TextBuilderError::invalid_scalar);
    assert(builder.byte_size() == 2);
    assert(builder.append(U'!'));
    auto result = builder.finish();
    assert(result && result->utf8() == "ok!");
}

} // namespace

int main() {
    test_append_and_finish();
    test_repeat_and_join();
    test_limit_retry_and_take();
    test_invalid_scalar_is_non_mutating();
}
