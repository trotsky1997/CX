// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/capnp_payload.hpp>

#include <cassert>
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
    // Tensor layouts require positive dimensions, so an empty tensor is the
    // rank-zero scalar case only when count is one. This test exercises a
    // nonzero shape with a zero-sized dimension as a rejected malformed input
    // at the API boundary.
    auto invalid = Tensor::allocate(DType::f32, {0, 3});
    assert(!invalid);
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

} // namespace

int main() {
    scalar_round_trip();
    empty_round_trip();
    noncontiguous_round_trip();
    malformed_and_limit_cases();
}
