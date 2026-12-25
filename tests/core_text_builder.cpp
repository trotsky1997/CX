// SPDX-License-Identifier: Apache-2.0

#include <array>
#include <cassert>
#include <limits>
#include <string_view>
#include <string>

#include <iostream>
#ifdef CX_CORE_MODULE_SIDE
import cx.core;
#else
#include <cx/core.hpp>
#endif

namespace {

cx::TextView text_view(std::string_view bytes) {
    auto checked = cx::TextView::check(bytes);
    assert(checked);
    return *checked;
}

void test_append_and_finish() {
    cx::TextBuilder builder(32);
    assert(builder.append(text_view(std::string_view("A\0B", 3))));
    assert(builder.append(U'€'));
    assert(builder.append(U'😀'));
    auto result = builder.finish();
    assert(result);
    assert(result->utf8() == std::string_view("A\0B€😀", 10));
    assert(builder.byte_size() == 10);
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

void test_repeat_fragments() {
    cx::TextBuilder builder(9);
    assert(builder.append(text_view("a")));
    const auto fragment = text_view(std::string_view("λ\0!", 4));
    assert(builder.append_repeat(fragment, 2));
    auto finished = builder.finish();
    assert(finished && finished->utf8() == std::string_view("aλ\0!λ\0!", 9));
    auto denied = builder.append_repeat(fragment, std::numeric_limits<std::size_t>::max());
    assert(!denied && denied.error() == cx::TextBuilderError::output_limit);
    auto unchanged = builder.finish();
    assert(unchanged && unchanged->utf8() == finished->utf8());
    assert(builder.append_repeat(text_view(""), std::numeric_limits<std::size_t>::max()));
    assert(builder.append_repeat(fragment, 0));
    assert(builder.byte_size() == 9);
    auto owned = builder.take();
    assert(owned && builder.empty());
    assert(builder.append_repeat(text_view("xy"), 2));
    auto retry = builder.finish();
    assert(retry && retry->utf8() == "xyxy");
    assert(owned->utf8() == std::string_view("aλ\0!λ\0!", 9));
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
    test_repeat_fragments();
    test_invalid_scalar_is_non_mutating();
    std::string src = "ab";
    cx::TextBuilder builder(2);
    assert(builder.append(text_view(src)));
    src.assign("xx");
    auto denied = builder.append(U'!');
    assert(!denied && builder.byte_size() == 2);
    auto owner = builder.take();
    assert(owner && owner->utf8() == "ab" && builder.empty());
    std::cout << "TRACE TextBuilder retained=" << owner->utf8() << " remaining=" << builder.byte_size() << '\n';
}
