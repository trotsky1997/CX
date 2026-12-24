// SPDX-License-Identifier: Apache-2.0
#include "cx/core/owned_text_slice.hpp"

#include <cassert>
#include <string>
#include <string_view>
#include <utility>

int main() {
    using cx::OwnedTextSlice;
    using cx::TextErrorCode;

    auto created = OwnedTextSlice::from_utf8("A\xE2\x82\xACZ");
    assert(created);
    OwnedTextSlice slice = std::move(*created);
    assert(slice.byte_size() == 5);
    assert(slice.code_points() == 3);

    auto middle = slice.slice_bytes(1, 3);
    assert(middle);
    assert(middle->utf8() == "\xE2\x82\xAC");
    assert(middle->code_points() == 1);

    auto split = slice.split_at(4);
    assert(split);
    assert(split->first.utf8() == "A\xE2\x82\xAC");
    assert(split->second.utf8() == "Z");

    auto bad_boundary = slice.slice_bytes(2, 1);
    assert(!bad_boundary);
    assert(bad_boundary.error().kind() == TextErrorCode::invalid_boundary);
    assert(bad_boundary.error().operation_id() == cx::TextOperation::text_slice_bytes);

    auto out_of_range = slice.slice_bytes(6, 0);
    assert(!out_of_range);
    assert(out_of_range.error().kind() == TextErrorCode::out_of_range);

    auto invalid = OwnedTextSlice::from_utf8(std::string_view("\xC0\x80", 2));
    assert(!invalid);
    assert(invalid.error().kind() == TextErrorCode::invalid_utf8);
    assert(invalid.error().byte_offset() == 0);

    OwnedTextSlice surviving;
    {
        std::string source = "hello";
        auto owned = OwnedTextSlice::from_utf8(source);
        assert(owned);
        surviving = owned->slice_bytes(1, 3).value();
        source.assign("gone");
        OwnedTextSlice moved = std::move(*owned);
        assert(moved.utf8() == "hello");
    }
    assert(surviving.utf8() == "ell");

    auto empty = slice.slice_bytes(5, 0);
    assert(empty && empty->empty());
    auto end_split = slice.split_at(5);
    assert(end_split);
    assert(end_split->first.utf8() == slice.utf8());
    assert(end_split->second.empty());

    return 0;
}
