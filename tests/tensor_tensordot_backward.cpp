// SPDX-License-Identifier: Apache-2.0
#include "cx/tensor/tensordot_backward.hpp"
#include "cx/tensor/tensordot.hpp"

#include <array>
#include <cassert>
#include <cstddef>
#include <vector>
#include <limits>
#include <cstdio>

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
        values.push_back(*read_f32(tensor.view(), index_from_linear(tensor.shape(), i)));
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
    auto grads = tensordot_backward(a.view(), b.view(), upstream.view(), axes_a, axes_b);
    assert(grads);
    auto grad_a = std::move(grads->first);
    auto grad_b = std::move(grads->second);
    expect(grad_a, {23, 29, 35, 53, 67, 81});
    expect(grad_b, {13, 18, 17, 24, 21, 30});

    // Scalar full contraction: both gradients reduce to the opposite input
    // multiplied by the scalar upstream gradient.
    auto scalar_upstream = make_tensor({}, {2});
    auto scalar_grads = tensordot_backward(a.view(), b.view(), scalar_upstream.view(), axes_a,
                                           std::array<std::size_t, 1>{0});
    // The preceding operands leave free axes, so a scalar upstream is invalid.
    assert(!scalar_grads);
    auto vector_a = make_tensor({2}, {2, 3});
    auto vector_b = make_tensor({2}, {5, 7});
    const std::array<std::size_t, 1> axis0{0};
    auto full = tensordot_backward(vector_a.view(), vector_b.view(), scalar_upstream.view(), axis0, axis0);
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
    auto outer = tensordot_backward(outer_a.view(), outer_b.view(), outer_upstream.view(),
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
    auto empty = tensordot_backward(empty_a.view(), empty_b.view(), empty_upstream.view(),
                                    axes_a, axes_b);
    assert(empty);
    auto empty_grad_a = std::move(empty->first);
    auto empty_grad_b = std::move(empty->second);
    expect(empty_grad_a, {});
    expect(empty_grad_b, {});

    // Two reordered contracted axes: preserve the pairing and original free-axis order.
    auto ma=make_tensor({2,1,2},{1,2,3,4});
    auto mb=make_tensor({2,3,2},{1,2,3,4,5,6,7,8,9,10,11,12});
    auto mg=make_tensor({1,3},{1,2,3});
    auto multi=tensordot_backward(ma.view(),mb.view(),mg.view(),
        std::array<std::size_t,2>{2,0},std::array<std::size_t,2>{0,2});
    assert(multi);expect(multi->first,{22,58,28,64});
    expect(multi->second,{1,3,2,6,3,9,2,4,4,8,6,12});
    // Both operand VJPs must retain cancellation residuals.
    const float hi=std::numeric_limits<float>::max();
    auto high_a=make_tensor({3,1},{hi,1,-hi});
    auto high_b=make_tensor({1,3},{hi,2,-hi});
    auto ones=make_tensor({3,3},{1,1,1,1,1,1,1,1,1});
    auto precise=tensordot_backward(high_a.view(),high_b.view(),ones.view(),axes_a,axes_b);
    assert(precise);expect(precise->first,{2,2,2});expect(precise->second,{1,1,1});
    // Actual forward, transposed weighted seed, and both gradients.
    auto fa=make_tensor({3,1},{2,2,2}),fb=make_tensor({1,3},{2,2,2});
    auto forward=tensordot(fa.view(),fb.view(),axes_a,axes_b);assert(forward);
    expect(*forward,{4,4,4,4,4,4,4,4,4});
    auto seed=make_tensor({3,3},{hi,1,-hi,-hi,hi,1,1,-hi,hi});
    auto transpose_seed=transpose(seed.layout(),std::array<std::size_t,2>{1,0});assert(transpose_seed);
    auto pair=tensordot_backward(fa.view(),fb.view(),{*transpose_seed,seed.view().storage},axes_a,axes_b,12);
    assert(pair);
    expect(pair->first,{2,2,2});expect(pair->second,{2,2,2});
    auto short_budget=tensordot_backward(fa.view(),fb.view(),{*transpose_seed,seed.view().storage},axes_a,axes_b,11);
    assert(!short_budget&&short_budget.error().code==ErrorCode::allocation);
    assert(pair->first.view().storage.data()!=fa.view().storage.data());
    assert(pair->second.view().storage.data()!=fb.view().storage.data());
    assert(write_f32(seed.view(),Shape{0,1},99));
    expect(pair->first,{2,2,2});expect(pair->second,{2,2,2});
    // Empty free axis on A: B is nonempty but gradient all zeros.
    auto zero_a=make_tensor({0,2},{});
    auto nonzero_b=make_tensor({2,1},{1,2});
    auto zero_y=make_tensor({0,1},{});
    auto zero_grad=tensordot_backward(zero_a.view(),nonzero_b.view(),zero_y.view(),axes_a,axes_b);
    assert(zero_grad);expect(zero_grad->first,{});expect(zero_grad->second,{0,0});
    std::puts("instrumentation: actual forward and strided seeded two-operand tensordot VJP retain finite residual, exact budget, independent owners");
}
