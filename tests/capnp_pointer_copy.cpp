// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_pointer_copy.hpp>

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <iostream>

namespace wire = ::cx::model::capnp::impl;

int main() {
    // A struct with two data words, a scalar list, and a nested struct exercises
    // preservation of unknown data words and recursively copied pointer fields.
    wire::Builder source_builder;
    auto root = source_builder.root().init_struct({2, 2});
    assert(root);
    assert(root->set_scalar<std::uint64_t>(0, 0x0123456789abcdefULL));
    assert(root->set_scalar<std::uint64_t>(64, 0xfedcba9876543210ULL));

    auto numbers = root->pointer(0);
    assert(numbers);
    auto number_list = numbers->init_list(wire::ElementSize::four_bytes, 3);
    assert(number_list);
    assert(number_list->set_scalar<std::uint32_t>(0, 7));
    assert(number_list->set_scalar<std::uint32_t>(1, 0xdeadbeefU));
    assert(number_list->set_scalar<std::uint32_t>(2, 42));

    auto nested_pointer = root->pointer(1);
    assert(nested_pointer);
    auto nested = nested_pointer->init_struct({1, 0});
    assert(nested);
    assert(nested->set_scalar<std::uint64_t>(0, 0xaabbccddeeff0011ULL));

    auto source_bytes = source_builder.finish();
    assert(source_bytes);
    auto reader = wire::Reader::parse(source_bytes->bytes());
    assert(reader);

    auto copied_bytes = ::cx::model::capnp::copy(reader->root());
    assert(copied_bytes);
    auto copied_reader = wire::Reader::parse(copied_bytes->bytes());
    assert(copied_reader);
    auto copied_root = copied_reader->root().as_struct();
    assert(copied_root);
    assert((copied_root->layout() == wire::StructLayout{2, 2}));
    auto first_word = copied_root->scalar<std::uint64_t>(0);
    auto second_word = copied_root->scalar<std::uint64_t>(64);
    assert(first_word && *first_word == 0x0123456789abcdefULL);
    assert(second_word && *second_word == 0xfedcba9876543210ULL);

    auto copied_numbers = copied_root->pointer(0).as_list();
    assert(copied_numbers);
    assert(copied_numbers->element_size() == wire::ElementSize::four_bytes);
    assert(copied_numbers->size() == 3);
    auto middle = copied_numbers->scalar<std::uint32_t>(1);
    assert(middle && *middle == 0xdeadbeefU);

    auto copied_nested = copied_root->pointer(1).as_struct();
    assert(copied_nested);
    auto nested_word = copied_nested->scalar<std::uint64_t>(0);
    assert(nested_word && *nested_word == 0xaabbccddeeff0011ULL);

    // Null root pointers remain null in the fresh message.
    wire::Builder null_builder;
    auto null_bytes = null_builder.finish();
    assert(null_bytes);
    auto null_reader = wire::Reader::parse(null_bytes->bytes());
    assert(null_reader);
    auto null_copy = ::cx::model::capnp::copy(null_reader->root());
    assert(null_copy);
    auto null_copy_reader = wire::Reader::parse(null_copy->bytes());
    assert(null_copy_reader && null_copy_reader->root().is_null());

    // Text is carried as its original byte-list representation, including NUL.
    wire::Builder text_builder;
    auto text_root = text_builder.root();
    assert(text_root.set_text("hello"));
    auto text_bytes = text_builder.finish();
    assert(text_bytes);
    auto text_reader = wire::Reader::parse(text_bytes->bytes());
    assert(text_reader);
    auto text_copy = ::cx::model::capnp::copy(text_reader->root());
    assert(text_copy);
    auto text_copy_reader = wire::Reader::parse(text_copy->bytes());
    assert(text_copy_reader);
    auto text = text_copy_reader->root().text();
    assert(text && *text == std::string_view("hello"));

    // Data may contain arbitrary bytes, including values invalid as UTF-8.
    constexpr std::array<std::byte, 3> payload{
        std::byte{0}, std::byte{0xff}, std::byte{0x7f}};
    wire::Builder data_builder;
    auto data_root = data_builder.root();
    assert(data_root.set_data(payload));
    auto data_bytes = data_builder.finish();
    assert(data_bytes);
    auto data_reader = wire::Reader::parse(data_bytes->bytes());
    assert(data_reader);
    auto data_copy = ::cx::model::capnp::copy(data_reader->root());
    assert(data_copy);
    auto data_copy_reader = wire::Reader::parse(data_copy->bytes());
    assert(data_copy_reader);
    auto data = data_copy_reader->root().data();
    assert(data && data->size() == payload.size());
    for (std::size_t i = 0; i < payload.size(); ++i) assert((*data)[i] == payload[i]);

    // Caller limits bound recursion and traversal.
    wire::Limits constrained;
    constrained.max_depth = 0;
    auto depth_limited = ::cx::model::capnp::copy(reader->root(), constrained);
    assert(!depth_limited && depth_limited.error().kind == wire::ErrorCode::limit);

    // Copy a real segmented pointer tree with an empty composite layout,
    // nonempty composite elements, pointer list, bit list and null fields.
    std::size_t source_size=0, segments=0;
    auto owning_copy=[&] {
        wire::Builder builder({},4);
        auto r=builder.root().init_struct({1,4}); assert(r);
        assert(r->set_scalar<std::uint64_t>(0,123));
        auto p0=r->pointer(0); assert(p0);
        auto empty=p0->init_struct_list({2,1},0); assert(empty);
        auto p1=r->pointer(1); assert(p1);
        auto rows=p1->init_struct_list({1,1},2); assert(rows);
        auto first=rows->structure(0),second=rows->structure(1); assert(first&&second);
        assert(first->set_scalar<std::uint64_t>(0,11)&&second->set_scalar<std::uint64_t>(0,22));
        auto label=second->pointer(0); assert(label&&label->set_text("second"));
        auto p2=r->pointer(2); assert(p2);
        auto pointers=p2->init_list(wire::ElementSize::pointer,2); assert(pointers);
        auto item=pointers->pointer(1); assert(item&&item->set_text("entry"));
        auto p3=r->pointer(3); assert(p3);
        auto bits=p3->init_list(wire::ElementSize::bit,3); assert(bits&&bits->set_scalar<bool>(1,true));
        auto image=builder.finish(); assert(image);
        source_size=image->size(); segments=builder.segment_count(); assert(segments>1);
        auto original=wire::Reader::parse(*image); assert(original);
        auto copied=::cx::model::capnp::copy(original->root()); assert(copied);
        return std::move(*copied);
    }(); // both source Reader and backing bytes have been destroyed.
    auto owned=wire::Reader::parse(owning_copy); assert(owned);
    auto tree=owned->root().as_struct(); assert(tree&&*tree->scalar<std::uint64_t>(0)==123);
    auto empty=tree->pointer(0).as_list(); assert(empty&&empty->size()==0);
    assert(empty->element_size()==wire::ElementSize::composite);
    assert((empty->structure_layout()==wire::StructLayout{2,1}));
    auto rows=tree->pointer(1).as_list(); assert(rows&&rows->size()==2);
    assert((rows->structure_layout()==wire::StructLayout{1,1}));
    auto one=rows->structure(0),two=rows->structure(1); assert(one&&two);
    assert(*one->scalar<std::uint64_t>(0)==11&&*two->scalar<std::uint64_t>(0)==22);
    assert(one->pointer(0).is_null()&&*two->pointer(0).text()=="second");
    auto ptrs=tree->pointer(2).as_list(); assert(ptrs&&ptrs->size()==2);
    auto null_item=ptrs->pointer(0),text_item=ptrs->pointer(1);
    assert(null_item&&null_item->is_null()&&text_item&&*text_item->text()=="entry");
    auto bits=tree->pointer(3).as_list(); assert(bits&&bits->size()==3);
    assert(!*bits->scalar<bool>(0)&&*bits->scalar<bool>(1)&&!*bits->scalar<bool>(2));
    std::cout<<"PASS native owning complete pointer-tree copy workflow\n"
             <<"Observed source_segments="<<segments<<" source_bytes="<<source_size
             <<" copied_bytes="<<owning_copy.size()<<" empty_count="<<empty->size()
             <<" empty_data_words="<<empty->structure_layout().data_words
             <<" empty_pointer_count="<<empty->structure_layout().pointer_count
             <<" composite_rows="<<rows->size()<<" pointer_items="<<ptrs->size()
             <<" bit_items="<<bits->size()<<" source_released=1\n";
    return 0;
}
