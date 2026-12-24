// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/where.hpp>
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
    auto offset = locate(view.layout, std::array<std::size_t, 1>{i}, view.storage.size());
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
}
