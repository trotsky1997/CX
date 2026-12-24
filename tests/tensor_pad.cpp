// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/pad.hpp>

#include <array>
#include <cassert>
#include <cstring>
#include <vector>

using namespace cx::tensor;

namespace {

Tensor make_f32(Shape shape, std::initializer_list<float> values) {
    std::vector<std::byte> bytes(values.size() * sizeof(float));
    std::size_t offset = 0;
    for (float value : values) {
        std::memcpy(bytes.data() + offset, &value, sizeof(value));
        offset += sizeof(value);
    }
    auto tensor = Tensor::from_bytes(DType::f32, std::move(shape), bytes);
    assert(tensor);
    return std::move(*tensor);
}

void expect_values(TensorView tensor, std::initializer_list<float> expected) {
    auto count = elements(tensor.shape());
    assert(count && *count == expected.size());
    std::size_t linear = 0;
    for (float item : expected) {
        auto value = read_f32(tensor, index_from_linear(tensor.shape(), linear++));
        assert(value && *value == item);
    }
}

void test_constant_and_axes() {
    auto input = make_f32({2, 2}, {1, 2, 3, 4});
    const std::array<std::size_t, 2> before{1, 0};
    const std::array<std::size_t, 2> after{0, 1};
    auto zero = pad_zero(input.view(), before, after);
    assert(zero && zero->shape() == Shape({3, 3}));
    expect_values(zero->view(), {0, 0, 0, 1, 2, 0, 3, 4, 0});

    auto valued = pad_f32_value(input.view(), before, after, -7.5f);
    assert(valued);
    expect_values(valued->view(), {-7.5f, -7.5f, -7.5f, 1, 2, -7.5f, 3, 4, -7.5f});
}

void test_edge_reflect_and_rank() {
    auto input = make_f32({3}, {10, 20, 30});
    const std::array<std::size_t, 1> before{2};
    const std::array<std::size_t, 1> after{3};
    auto edge = pad_edge(input.view(), before, after);
    assert(edge && edge->shape() == Shape({8}));
    expect_values(edge->view(), {10, 10, 10, 20, 30, 30, 30, 30});
    auto reflected = pad_reflect(input.view(), before, after);
    assert(reflected);
    expect_values(reflected->view(), {30, 20, 10, 20, 30, 20, 10, 20});

    auto scalar = make_f32({}, {42});
    const std::array<std::size_t, 0> none{};
    auto scalar_copy = pad_zero(scalar.view(), none, none);
    assert(scalar_copy && scalar_copy->shape().empty());
    expect_values(scalar_copy->view(), {42});
}

void test_strided_view_and_dtype() {
    auto backing = make_f32({2, 3}, {1, 2, 3, 4, 5, 6});
    auto sliced_layout = slice(backing.layout(), 1, 0, 3, 2);
    assert(sliced_layout);
    TensorView sliced{*sliced_layout, backing.view().storage};
    const std::array<std::size_t, 2> before{0, 1};
    const std::array<std::size_t, 2> after{0, 1};
    auto padded = pad_zero(sliced, before, after);
    assert(padded && padded->shape() == Shape({2, 4}));
    expect_values(padded->view(), {0, 1, 3, 0, 0, 4, 6, 0});

    const std::array<std::int32_t, 2> ints{11, -4};
    const auto* raw = reinterpret_cast<const std::byte*>(ints.data());
    auto integer = Tensor::from_bytes(DType::i32, Shape{2}, std::span<const std::byte>(raw, sizeof(ints)));
    assert(integer);
    const std::array<std::size_t, 1> one{1};
    auto padded_integer = pad_edge(integer->view(), one, one);
    assert(padded_integer && padded_integer->dtype() == DType::i32);
    const std::array<std::int32_t, 4> expected{11, 11, -4, -4};
    assert(std::memcmp(padded_integer->view().storage.data(), expected.data(), sizeof(expected)) == 0);
}

void test_invalid_reflect_and_shapes() {
    auto singleton = make_f32({1}, {3});
    const std::array<std::size_t, 1> one{1};
    const std::array<std::size_t, 1> none{0};
    auto invalid = pad_reflect(singleton.view(), one, none);
    assert(!invalid && invalid.error().code == ErrorCode::invalid_shape);

    auto input = make_f32({2}, {1, 2});
    const std::array<std::size_t, 2> wrong{0, 0};
    const std::array<std::size_t, 1> valid{1};
    auto bad_rank = pad_zero(input.view(), wrong, valid);
    assert(!bad_rank && bad_rank.error().code == ErrorCode::invalid_shape);
}

} // namespace

int main() {
    test_constant_and_axes();
    test_edge_reflect_and_rank();
    test_strided_view_and_dtype();
    test_invalid_reflect_and_shapes();
}
