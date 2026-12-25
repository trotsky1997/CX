// SPDX-License-Identifier: Apache-2.0

#include <array>
#include <cassert>
#include <cstddef>
#include <limits>
#include <optional>
#include <string_view>

#include <iostream>
#include <span>
#include <string>
#ifdef CX_CORE_MODULE_SIDE
import cx.core;
#else
#include <cx/core.hpp>
#endif

namespace {

cx::TextView checked(std::string_view bytes) {
    const auto result = cx::TextView::check(bytes);
    assert(result.has_value());
    return *result;
}

void test_empty_and_ascii() {
    const auto empty = checked("");
    const auto word = checked("kitten");
    assert(cx::edit_distance(empty, empty) == 0);
    assert(cx::edit_distance(empty, word) == 6);
    assert(cx::edit_distance(word, empty) == 6);
    assert(cx::edit_distance(word, word, 0) == 0);
    assert(!cx::edit_distance(empty, word, 5));
    assert(cx::edit_distance(empty, word, 6) == 6);
    assert(cx::edit_distance(word, checked("sitting")) == 3);
    assert(!cx::edit_distance(word, checked("sitting"), 2));
    assert(cx::edit_distance(word, checked("sitting"), 3) == 3);
    assert(cx::edit_distance(checked("ab"), checked("ba")) == 2);
    assert(!cx::edit_distance(checked("a"), checked("b"), 0));
    assert(cx::edit_distance(word, checked("sitting"),
                             std::numeric_limits<std::size_t>::max()) == 3);
}

void test_unicode_scalars() {
    // UTF-8 byte escapes keep the source independent of the compiler's
    // execution character set.
    const auto cafe = checked("caf\xC3\xA9");
    const auto plain = checked("cafe");
    assert(cx::edit_distance(cafe, plain) == 1);
    assert(cx::edit_distance(plain, cafe, 1) == 1);
    assert(!cx::edit_distance(cafe, plain, 0));
    assert(cx::edit_distance(checked(""), cafe) == 4);
    assert(cx::edit_distance(checked("\xC3\xA9"), checked("\xC3\xA8")) == 1);
    assert(cx::edit_distance(checked("\xF0\x9F\x98\x80"), checked("x")) == 1);
    assert(cx::edit_distance(checked(""), checked("\xF0\x9F\x98\x80")) == 1);
    // A combining mark is a separate scalar.
    assert(cx::edit_distance(checked("\xC3\xA9"), checked("e\xCC\x81")) == 2);
    assert(cx::edit_distance(checked(std::string_view("a\0b", 3)), checked("ab")) == 1);
}

void test_banded_distance() {
    const std::array words{
        checked(""), checked("a"), checked("b"), checked("ab"),
        checked("ba"), checked("abba"), checked("abcde"),
        checked("\xC3\xA9"), checked("a\xC3\xA9"), checked("\xC3\xA9" "ab")};
    for (const auto a : words) {
        for (const auto b : words) {
            const auto exact = cx::edit_distance(a, b);
            assert(exact);
            assert(exact == cx::edit_distance(b, a));
            for (std::size_t bound = 0; bound <= 6; ++bound) {
                const auto limited = cx::edit_distance(a, b, bound);
                if (*exact <= bound) assert(limited == exact);
                else assert(!limited);
            }
        }
    }
}

void test_suggestions() {
    const auto query = checked("caf\xC3\xA9");
    const std::array candidates{
        checked("cafe"), checked("caf\xC3\xA8"), checked("caf\xC3\xA9"), checked("caf\xC3\xA9")};
    const auto exact = cx::nearest_suggestion(query, candidates);
    assert(exact && exact->index == 2 && exact->distance == 0);
    const auto tie = cx::nearest_suggestion(query, std::span(candidates).first(2), 1);
    assert(tie && tie->index == 0 && tie->distance == 1);
    assert(!cx::nearest_suggestion(query, std::span(candidates).first(2), 0));
    assert(!cx::nearest_suggestion(query, std::span<const cx::TextView>{}));
    const std::array empty_candidates{checked("abc"), checked("")};
    const auto empty = cx::nearest_suggestion(checked(""), empty_candidates, 0);
    assert(empty && empty->index == 1 && empty->distance == 0);
    assert(!cx::nearest_suggestion(query, empty_candidates, 1));
}

} // namespace

int main() {
    test_empty_and_ascii();
    test_unicode_scalars();
    test_banded_distance();
    test_suggestions();
    std::string owner="caf\xC3\xA9";
    const std::array candidates{checked("cafe"),checked(owner)};
    auto suggestion=cx::nearest_suggestion(checked(owner),candidates,1);
    assert(suggestion && suggestion->index==1 && suggestion->distance==0);
    owner.assign("mutated");
    assert(suggestion->index==1 && suggestion->distance==0);
    std::cout<<"instrumentation: Unicode scalar candidate selection retains independent index after source mutation\n";
}
