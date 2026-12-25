// SPDX-License-Identifier: Apache-2.0


#include <cassert>
#include <cstddef>
#include <string_view>

#include <iostream>
#ifdef CX_CORE_MODULE_SIDE
import cx.core;
#else
#include <cx/core.hpp>
#endif

namespace {

cx::TextView checked(std::string_view bytes) {
    auto view = cx::TextView::check(bytes);
    assert(view);
    return *view;
}

void expect_cluster(std::string_view input, std::size_t start,
                    std::size_t end, std::uint8_t width) {
    const auto text = checked(input);
    const auto cluster = cx::grapheme_at(text, start);
    assert(cluster);
    assert(cluster->byte_start == start);
    assert(cluster->byte_end == end);
    assert(cluster->width == width);
    const auto next = cx::grapheme_next_boundary(text, start);
    assert(next && *next == end);
    const auto previous = cx::grapheme_previous_boundary(text, end);
    assert(previous && *previous == start);
}

} // namespace

int main() {
    expect_cluster("a", 0, 1, 1);
    expect_cluster("e\xCC\x81", 0, 3, 1);                 // combining acute
    expect_cluster("\xE2\x9D\xA4\xEF\xB8\x8F", 0, 6, 2); // heart + VS16
    expect_cluster("\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD", 0, 8, 2); // emoji modifier
    expect_cluster("\xF0\x9F\x87\xBA\xF0\x9F\x87\xB8", 0, 8, 2); // RI pair
    expect_cluster("\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x92\xBB", 0, 11, 2); // ZWJ
    expect_cluster("\r\n", 0, 2, 0);

    const auto mixed = checked("a\xCC\x81" "b");
    auto next = cx::grapheme_next_boundary(mixed, 0);
    assert(next && *next == 3);
    next = cx::grapheme_next_boundary(mixed, 3);
    assert(next && *next == 4);
    auto previous = cx::grapheme_previous_boundary(mixed, 4);
    assert(previous && *previous == 3);
    previous = cx::grapheme_previous_boundary(mixed, 3);
    assert(previous && *previous == 0);

    const auto flag_run = checked("\xF0\x9F\x87\xBA\xF0\x9F\x87\xB8\xF0\x9F\x87\xA8" "\r\n");
    std::size_t at = 0; unsigned total_width = 0, clusters = 0;
    while (at < flag_run.utf8().size()) {
        const auto item = cx::grapheme_at(flag_run, at);
        assert(item);
        total_width += item->width; ++clusters; at = item->byte_end;
    }
    assert(at == 14 && clusters == 3 && total_width == 4);
    std::cout << "TRACE grapheme clusters=" << clusters << " width=" << total_width << " final byte=" << at << '\n';
    const auto empty = checked("");
    next = cx::grapheme_next_boundary(empty, 0);
    assert(next && *next == 0);
    previous = cx::grapheme_previous_boundary(empty, 0);
    assert(previous && *previous == 0);

    const auto invalid = cx::grapheme_next_boundary(checked("abc"), 4);
    assert(!invalid && invalid.error().kind == cx::GraphemeErrorCode::out_of_range);
    const auto inside_cluster = cx::grapheme_next_boundary(checked("e\xCC\x81"), 1);
    assert(!inside_cluster && inside_cluster.error().kind == cx::GraphemeErrorCode::invalid_boundary);
    const auto end = cx::grapheme_at(checked("abc"), 3);
    assert(!end && end.error().kind == cx::GraphemeErrorCode::out_of_range);
}
