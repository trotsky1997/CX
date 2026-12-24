// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_pointer_copy.hpp>

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <string_view>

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
    assert(copied_root->layout() == wire::StructLayout{2, 2});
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

    return 0;
}
