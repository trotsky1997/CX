// SPDX-License-Identifier: Apache-2.0
#include <cassert>
#include <cstddef>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>
#ifdef CX_CORE_MODULE_SIDE
import cx.core;
#else
#include <cx/core/owned_text_slice.hpp>
#endif

template<class T> concept BorrowUtf8 = requires(T&& value) { static_cast<T&&>(value).utf8(); };
template<class T> concept SliceFactory = requires(T value) { cx::OwnedTextSlice::from_utf8(value); };
static_assert(!SliceFactory<std::nullptr_t>);

template<class T> concept BorrowView = requires(T&& value) { static_cast<T&&>(value).view(); };
static_assert(BorrowUtf8<cx::OwnedTextSlice&> && BorrowUtf8<const cx::OwnedTextSlice&>);
static_assert(BorrowView<cx::OwnedTextSlice&> && BorrowView<const cx::OwnedTextSlice&>);
static_assert(!BorrowUtf8<cx::OwnedTextSlice> && !BorrowUtf8<const cx::OwnedTextSlice>);
static_assert(!BorrowView<cx::OwnedTextSlice> && !BorrowView<const cx::OwnedTextSlice>);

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

    // Offsets are relative to a sub-slice whose backing string starts earlier.
    auto tail = slice.slice_bytes(1, 4);
    assert(tail);
    auto nested = tail->split_at(3);
    assert(nested && nested->first.utf8() == "\xE2\x82\xAC" &&
           nested->second.utf8() == "Z");
    auto continuation = tail->split_at(1);
    assert(!continuation && continuation.error().kind() == TextErrorCode::invalid_boundary);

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
    const OwnedTextSlice& shared = surviving;
    const auto view = shared.view();
    assert(view && view->utf8() == "ell");

    auto empty = slice.slice_bytes(5, 0);
    assert(empty && empty->empty());
    auto end_split = slice.split_at(5);
    assert(end_split);
    assert(end_split->first.utf8() == slice.utf8());
    assert(end_split->second.empty());

    auto start_split = slice.split_at(0);
    assert(start_split && start_split->first.empty());
    assert(start_split->second.utf8() == slice.utf8());
    auto invalid_split = slice.split_at(2);
    assert(!invalid_split && invalid_split.error().kind() == TextErrorCode::invalid_boundary);
    assert(!slice.split_at(-1));
    assert(!slice.split_at(6));
    OwnedTextSlice empty_owner;
    auto empty_owner_slice = empty_owner.slice_bytes(0, 0);
    assert(empty_owner_slice && empty_owner_slice->empty());
    auto empty_split = empty_owner.split_at(0);
    assert(empty_split && empty_split->first.empty() && empty_split->second.empty());
    auto moved = std::move(slice);
    assert(moved.utf8() == "A\xE2\x82\xACZ");
    assert(slice.empty() && slice.utf8().empty() && slice.byte_size() == 0);
    assert(slice.split_at(0));
    empty_owner = std::move(moved);
    assert(empty_owner.byte_size() == 5 && moved.empty());
    empty_owner = std::move(empty_owner);
    assert(empty_owner.byte_size() == 5);

    // Array construction preserves interior NUL and validates bytes after it.
    auto literal = OwnedTextSlice::from_utf8("A\0B");
    assert(literal && literal->byte_size() == 3 && literal->code_points() == 3);
    assert(literal->utf8() == std::string_view("A\0B",3));
    const char invalid_after_nul[] = {'A','\0',static_cast<char>(0xC0),static_cast<char>(0x80),'\0'};
    auto bad = OwnedTextSlice::from_utf8(invalid_after_nul);
    assert(!bad && bad.error().kind() == TextErrorCode::invalid_utf8 && bad.error().byte_offset() == 2);
    OwnedTextSlice retained;
    {
        // Nonterminated bounded input: no C-string scan beyond its extent.
        char source_bytes[] = {'Q','\0',static_cast<char>(0xE2),static_cast<char>(0x82),static_cast<char>(0xAC),'Z'};
        auto owner = OwnedTextSlice::from_utf8(source_bytes);
        assert(owner && owner->byte_size()==6 && owner->code_points()==4);
        auto sub = owner->slice_bytes(1,4);
        assert(sub && sub->byte_size()==4 && sub->code_points()==2);
        auto tail_pair = sub->split_at(1);
        assert(tail_pair && tail_pair->first.utf8()==std::string_view("\0",1));
        assert(tail_pair->second.utf8()=="\xE2\x82\xAC");
        retained = std::move(*sub);
        for (char& c:source_bytes) c='?';
        assert(owner->utf8()[0]=='Q' && sub->empty());
    }
    auto borrowed = retained.view();
    assert(borrowed && borrowed->utf8()==std::string_view("\0\xE2\x82\xAC",4));
    assert(retained.code_points()==2);
    auto text = cx::Text::from_utf8("x\0y");
    assert(text);
    auto from_text = OwnedTextSlice::from_text(std::move(*text));
    assert(text->empty() && from_text.utf8()==std::string_view("x\0y",3));
    assert(from_text.slice_bytes(1,1).value().byte_size()==1);
    std::cout<<"instrumentation: bounded array NUL and full UTF-8 validation, moved/destroyed source-independent sub-owner and Text transfer\n";
    return 0;
}
