// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/where.hpp>
#include <cx/tensor/compare.hpp>
#include <bit>
#include <cstdio>
#include <array>
#include <cassert>
#include <cstring>

using namespace cx::tensor;

namespace {
Tensor make_f32(Shape shape, std::initializer_list<float> values) {
    auto result = Tensor::allocate(DType::f32, std::move(shape));
    assert(result);
    auto view = result->view();
    std::size_t i = 0;
    for (float value : values) std::memcpy(view.storage.data() + i++ * sizeof(float), &value, sizeof(value));
    return std::move(*result);
}
Tensor make_u8(Shape shape, std::initializer_list<std::uint8_t> values) {
    auto result = Tensor::allocate(DType::u8, std::move(shape));
    assert(result);
    auto view = result->view();
    std::size_t i = 0;
    for (auto value : values) view.storage[i++] = static_cast<std::byte>(value);
    return std::move(*result);
}
float at(TensorView view, std::size_t i) {
    float value;
    auto offset = locate(view.layout, index_from_linear(view.shape(),i), view.storage.size());
    assert(offset);
    std::memcpy(&value, view.storage.data() + *offset, sizeof(value));
    return value;
}
}

int main() {
    // Three-way broadcasting: [2,1] mask and [1,3] branches -> [2,3].
    auto mask = make_u8({2, 1}, {1, 0});
    auto yes = make_f32({1, 3}, {1, 2, 3});
    auto no = make_f32({1, 3}, {7, 8, 9});
    auto selected = where(mask.view(), yes.view(), no.view());
    assert(selected && selected->shape() == Shape({2, 3}));
    assert(at(selected->view(), 0) == 1 && at(selected->view(), 1) == 2 && at(selected->view(), 2) == 3);
    assert(at(selected->view(), 3) == 7 && at(selected->view(), 4) == 8 && at(selected->view(), 5) == 9);

    // Noncontiguous mask and branch layouts are read using their logical strides.
    auto wide_mask = make_u8({2, 2}, {1, 0, 0, 1});
    auto transposed_mask_layout = transpose(wide_mask.layout(), std::array<std::size_t, 2>{1, 0});
    assert(transposed_mask_layout);
    TensorView transposed_mask{*transposed_mask_layout, wide_mask.view().storage};
    auto branch = make_f32({2, 2}, {10, 20, 30, 40});
    auto transposed_branch_layout = transpose(branch.layout(), std::array<std::size_t, 2>{1, 0});
    assert(transposed_branch_layout);
    TensorView transposed_branch{*transposed_branch_layout, branch.view().storage};
    auto zeros = make_f32({2, 2}, {0, 0, 0, 0});
    auto view_result = where(transposed_mask, transposed_branch, zeros.view());
    assert(view_result && view_result->shape() == Shape({2, 2}));
    assert(at(view_result->view(), 0) == 10 && at(view_result->view(), 1) == 0);
    assert(at(view_result->view(), 2) == 0 && at(view_result->view(), 3) == 40);

    // Unit: nonzero mask fills; zero preserves data including original bits.
    auto original = make_f32({3}, {-0.0f, 5.0f, 7.0f});
    auto nonbinary = make_u8({3}, {0, 2, 255});
    auto filled = masked_fill_f32(original.view(), nonbinary.view(), -3.0f, 12);
    assert(filled && filled->shape() == Shape({3}));
    assert(std::bit_cast<std::uint32_t>(at(filled->view(), 0)) == 0x80000000u);
    assert(at(filled->view(), 1) == -3 && at(filled->view(), 2) == -3);
    auto short_budget = masked_fill_f32(original.view(), nonbinary.view(), -3, 11);
    assert(!short_budget && short_budget.error().code == ErrorCode::allocation);
    auto wrong_mask = masked_fill_f32(original.view(), original.view(), 0);
    assert(!wrong_mask && wrong_mask.error().code == ErrorCode::dtype);
    auto wrong_input = masked_fill_f32(nonbinary.view(), nonbinary.view(), 0);
    assert(!wrong_input && wrong_input.error().code == ErrorCode::dtype);
    auto wrong_shape = masked_fill_f32(original.view(), wide_mask.view(), 0);
    assert(!wrong_shape && wrong_shape.error().code == ErrorCode::incompatible_shape);
    auto empty = Tensor::allocate(DType::f32, {0,3}, 0);
    auto empty_mask = make_u8({1,3}, {0,1,255});
    assert(empty);
    auto empty_fill = masked_fill_f32(empty->view(), empty_mask.view(), 9, 0);
    assert(empty_fill && empty_fill->shape() == Shape({0,3}) && empty_fill->view().storage.empty());

    // Real operator composition instrumentation: compare a strided view to a
    // scalar, fill a broadcast row from the generated owning mask, then mutate
    // both original owners. The independent result must retain exact values.
    auto strided_source = make_f32({2,3}, {-1, 2, 20, 4, -5, -60});
    auto strided_layout = transpose(strided_source.layout(), std::array<std::size_t,2>{1,0});
    assert(strided_layout);
    TensorView strided{*strided_layout, strided_source.view().storage};
    auto zero = make_f32({}, {0});
    auto generated = compare(CompareOp::lt, strided, zero.view());
    assert(generated && generated->shape() == Shape({3,2}));
    auto row = make_f32({1,2}, {11,22});
    auto composed = masked_fill_f32(row.view(), generated->view(), 99, 24);
    assert(composed && composed->shape() == Shape({3,2}));
    assert(composed->view().storage.size() == 24);
    const std::array<float,6> expected{99,22,11,99,11,99};
    std::memset(row.view().storage.data(), 0, row.view().storage.size());
    std::memset(generated->view().storage.data(), 0, generated->view().storage.size());
    std::memset(strided_source.view().storage.data(), 0, strided_source.view().storage.size());
    unsigned retained = 0;
    for (std::size_t i=0; i<expected.size(); ++i) {
        assert(at(composed->view(),i) == expected[i]);
        ++retained;
    }
    std::printf("masked_fill compare broadcast=%zu bytes=%zu retained=%u empty_bytes=%zu typed_errors=4\n",
                composed->shape().size(), composed->view().storage.size(), retained,
                empty_fill->view().storage.size());
}
