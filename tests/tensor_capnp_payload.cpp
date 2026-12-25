// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/capnp_payload.hpp>

#include <cassert>
#include <bit>
#include <array>
#include <cstring>
#include <cstdint>
#include <string_view>
#include <vector>

namespace {
namespace tc = cx::tensor::capnp;
using cx::tensor::DType;
using cx::tensor::Shape;
using cx::tensor::Tensor;

void scalar_round_trip() {
    auto tensor = Tensor::allocate(DType::f32, {});
    assert(tensor);
    assert(cx::tensor::write_f32(tensor->view(), {}, 3.25f));
    auto encoded = tc::encode_payload(tensor->view());
    assert(encoded);
    auto decoded = tc::decode_payload(encoded->bytes());
    assert(decoded);
    assert(decoded->shape().empty());
    auto value = cx::tensor::read_f32(decoded->view(), {});
    assert(value && *value == 3.25f);
}

void empty_round_trip() {
    auto empty=Tensor::allocate(DType::f32,{2,0,3});
    assert(empty && empty->view().storage.empty());
    tc::PayloadLimits limits;limits.max_elements=0;limits.max_storage_bytes=0;
    auto encoded=tc::encode_payload(empty->view(),limits);assert(encoded);
    auto decoded=tc::decode_payload(encoded->bytes(),limits);assert(decoded);
    assert(decoded->shape()==Shape({2,0,3}) && decoded->view().storage.empty());
    auto scalar=Tensor::allocate(DType::f32,{});assert(scalar);
    assert(!tc::encode_payload(scalar->view(),limits));
    auto ordinary=tc::encode_payload(scalar->view());assert(ordinary);
    auto reject=tc::decode_payload(ordinary->bytes(),limits);
    assert(!reject && reject.error().kind==cx::model::capnp::impl::ErrorCode::limit);
    limits.max_dimension=2;
    assert(!tc::encode_payload(empty->view(),limits));
    assert(!tc::decode_payload(encoded->bytes(),limits));
}

void noncontiguous_round_trip() {
    auto tensor = Tensor::allocate(DType::f32, {2, 3});
    assert(tensor);
    for (std::size_t i = 0; i < 2; ++i)
        for (std::size_t j = 0; j < 3; ++j)
            assert(cx::tensor::write_f32(tensor->view(), Shape{i, j},
                                         static_cast<float>(i * 10 + j)));
    const std::size_t permutation[] = {1, 0};
    auto transposed_layout = cx::tensor::transpose(tensor->layout(), permutation);
    assert(transposed_layout);
    cx::tensor::TensorView view{*transposed_layout, tensor->view().storage};
    auto encoded = tc::encode_payload(view);
    assert(encoded);
    auto decoded = tc::decode_payload(encoded->bytes());
    assert(decoded);
    assert((decoded->shape() == Shape{3, 2}));
    auto first = cx::tensor::read_f32(decoded->view(), Shape{2, 1});
    assert(first && *first == 12.0f);
}

void malformed_and_limit_cases() {
    auto tensor = Tensor::allocate(DType::f32, {2, 2});
    assert(tensor);
    auto encoded = tc::encode_payload(tensor->view());
    assert(encoded);
    auto bytes = encoded->bytes();
    assert(!tc::decode_payload(bytes.first(bytes.size() / 2)));
    tc::PayloadLimits limits;
    limits.max_rank = 1;
    assert(!tc::decode_payload(bytes, limits));
    limits = {};
    limits.max_storage_bytes = 4;
    assert(!tc::decode_payload(bytes, limits));
    limits = {};
    limits.max_message_bytes = bytes.size() - 1;
    assert(!tc::decode_payload(bytes, limits));
}

void wire_and_owner_probe() {
    namespace wire=cx::model::capnp::impl;
    const std::array<std::uint32_t,3> pattern{0x3f800000,0x80000000,0x7fc12345};
    auto source=Tensor::from_bytes(DType::f32,{3},std::as_bytes(std::span(pattern)));assert(source);
    auto encoded=tc::encode_payload(source->view());assert(encoded);
    auto exact=tc::PayloadLimits{};exact.max_message_bytes=encoded->size();exact.max_storage_bytes=12;
    auto bounded=tc::encode_payload(source->view(),exact);assert(bounded);
    auto decoded=tc::decode_payload(bounded->bytes(),exact);assert(decoded);
    {
        auto reader=wire::Reader::parse(bounded->bytes());assert(reader);
        auto root=reader->root().as_struct();assert(root);
        auto shape=root->pointer(0).as_list();assert(shape && shape->size()==1);
        auto dimension=shape->scalar<std::uint64_t>(0);assert(dimension && *dimension==3);
        auto bytes=root->pointer(1).as_list();assert(bytes && bytes->size()==12);
        for(std::size_t i=0;i<pattern.size();++i) for(unsigned j=0;j<4;++j){
            auto byte=bytes->scalar<std::uint8_t>(i*4+j);assert(byte);
            assert(*byte==((pattern[i]>>(j*8))&255));
        }
    }
    exact.max_message_bytes--;
    assert(!tc::encode_payload(source->view(),exact));
    assert(!tc::decode_payload(bounded->bytes(),exact));
    bounded->clear();encoded->clear();
    assert(cx::tensor::write_f32(source->view(),Shape{0},99));
    assert(std::memcmp(decoded->view().storage.data(),pattern.data(),sizeof(pattern))==0);
}

} // namespace

int main() {
    scalar_round_trip();
    empty_round_trip();
    noncontiguous_round_trip();
    malformed_and_limit_cases();
    wire_and_owner_probe();
}
