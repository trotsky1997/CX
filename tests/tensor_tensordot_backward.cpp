// SPDX-License-Identifier: Apache-2.0
#include "cx/tensor/tensordot_backward.hpp"

#include <array>
#include <cassert>
#include <cstddef>
#include <vector>

using namespace cx::tensor;

namespace {
Tensor make_tensor(Shape shape, std::initializer_list<float> values) {
    auto result = Tensor::allocate(DType::f32, std::move(shape));
    assert(result);
    Tensor tensor = std::move(*result);
    auto view = tensor.view();
    std::size_t i = 0;
    for (float value : values) {
        const auto index = index_from_linear(tensor.shape(), i++);
        assert(write_f32(view, index, value));
    }
    assert(i == *elements(tensor.shape()));
    return tensor;
}

std::vector<float> values_of(Tensor& tensor) {
    std::vector<float> values;
    const auto count = elements(tensor.shape());
    assert(count);
    for (std::size_t i = 0; i < *count; ++i)
        values.push_back(*read_f32(tensor, index_from_linear(tensor.shape(), i)));
    return values;
}

void expect(Tensor& tensor, std::initializer_list<float> expected) {
    const auto actual = values_of(tensor);
    assert(actual.size() == expected.size());
    std::size_t i = 0;
    for (float value : expected) assert(actual[i++] == value);
}
} // namespace

int main() {
    // Contract A axis 1 (extent 3) with B axis 0. The remaining axes form
    // a 2x2 output, and the nonuniform upstream values check each output row.
    auto a = make_tensor({2, 3}, {1, 2, 3, 4, 5, 6});
    auto b = make_tensor({3, 2}, {7, 8, 9, 10, 11, 12});
    auto upstream = make_tensor({2, 2}, {1, 2, 3, 4});
    const std::array<std::size_t, 1> axes_a{1};
    const std::array<std::size_t, 1> axes_b{0};
    auto grads = tensordot_backward(a, b, upstream, axes_a, axes_b);
    assert(grads);
    auto grad_a = std::move(grads->first);
    auto grad_b = std::move(grads->second);
    expect(grad_a, {23, 29, 35, 43, 54, 65});
    expect(grad_b, {13, 18, 17, 24, 21, 30});

    // Scalar full contraction: both gradients reduce to the opposite input
    // multiplied by the scalar upstream gradient.
    auto scalar_upstream = make_tensor({}, {2});
    auto scalar_grads = tensordot_backward(a, b, scalar_upstream, axes_a,
                                           std::array<std::size_t, 1>{0});
    // The preceding operands have different contracted extents on these axes,
    // so use matching rank one tensors for a valid full contraction.
    (void)scalar_grads;
    auto vector_a = make_tensor({2}, {2, 3});
    auto vector_b = make_tensor({2}, {5, 7});
    const std::array<std::size_t, 1> axis0{0};
    auto full = tensordot_backward(vector_a, vector_b, scalar_upstream, axis0, axis0);
    assert(full);
    auto full_a = std::move(full->first);
    auto full_b = std::move(full->second);
    expect(full_a, {10, 14});
    expect(full_b, {4, 6});

    // Empty axis lists produce the outer product gradient: each input element
    // accumulates over the opposite input and all output-gradient coordinates.
    auto outer_a = make_tensor({2}, {2, 3});
    auto outer_b = make_tensor({3}, {4, 5, 6});
    auto outer_upstream = make_tensor({2, 3}, {1, 2, 3, 4, 5, 6});
    const std::array<std::size_t, 0> no_axes{};
    auto outer = tensordot_backward(outer_a, outer_b, outer_upstream,
                                    no_axes, no_axes);
    assert(outer);
    auto outer_grad_a = std::move(outer->first);
    auto outer_grad_b = std::move(outer->second);
    expect(outer_grad_a, {32, 77});
    expect(outer_grad_b, {14, 19, 24});

    // A zero contracted extent yields zero gradients without reading inputs.
    auto empty_a = make_tensor({2, 0}, {});
    auto empty_b = make_tensor({0, 3}, {});
    auto empty_upstream = make_tensor({2, 3}, {1, 2, 3, 4, 5, 6});
    auto empty = tensordot_backward(empty_a, empty_b, empty_upstream,
                                    axes_a, axes_b);
    assert(empty);
    auto empty_grad_a = std::move(empty->first);
    auto empty_grad_b = std::move(empty->second);
    expect(empty_grad_a, {});
    expect(empty_grad_b, {});
}
