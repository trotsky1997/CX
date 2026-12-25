// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/convolution_backward.hpp>
#include <array>
#include <stop_token>
#include <limits>

namespace {
using namespace cx::tensor;
void expect(TensorView value, const Shape& shape, std::initializer_list<float> expected) {
    REQUIRE(value.shape() == shape);
    REQUIRE(elements(shape).value() == expected.size());
    std::size_t i = 0;
    for (float scalar : expected) {
        auto actual = read_f32(value, index_from_linear(shape, i++));
        REQUIRE(actual && tensor_test::near(*actual, scalar));
    }
}
void strided_operands_and_weighted_upstream() {
    auto input_storage = tensor_test::make({1,1,3,3}, {1,4,7,2,5,8,3,6,9});
    auto weight_storage = tensor_test::make({1,1,2,2}, {1,0,2,-1});
    auto upstream_storage = tensor_test::make({1,1,2,2}, {1,3,2,4});
    const std::array<std::size_t,4> permutation{0,1,3,2};
    auto input_layout = transpose(input_storage.layout(), permutation);
    auto weight_layout = transpose(weight_storage.layout(), permutation);
    auto upstream_layout = transpose(upstream_storage.layout(), permutation);
    REQUIRE(input_layout && weight_layout && upstream_layout);
    TensorView input{*input_layout, input_storage.view().storage};
    TensorView weights{*weight_layout, weight_storage.view().storage};
    TensorView upstream{*upstream_layout, upstream_storage.view().storage};
    auto gradients = conv2d_backward(input, weights, upstream, {}, true);
    REQUIRE(gradients && gradients->bias);
    expect(gradients->input.view(), {1,1,3,3}, {1,4,4,3,9,6,0,-3,-4});
    expect(gradients->weights.view(), {1,1,2,2}, {37,47,67,77});
    expect(gradients->bias->view(), {1}, {10});
    REQUIRE(write_f32(gradients->input.view(), Shape{0,0,0,0}, 999));
    REQUIRE(tensor_test::at(input, {0,0,0,0}) == 1);
    REQUIRE(tensor_test::at(weights, {0,0,0,1}) == 2);
}
void grouped_strided_dilated_and_asymmetric_padding() {
    auto input = tensor_test::make({1,2,3,3}, {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18});
    auto weights = tensor_test::make({2,1,2,2}, {1,0,0,1,2,0,0,-1});
    auto upstream = tensor_test::make({1,2,1,1}, {3,4});
    Conv2DOptions options;
    options.groups = 2;
    options.stride = {2,2};
    options.dilation = {2,2};
    options.padding = {1,0,1,0};
    auto result = conv2d_backward(input.view(), weights.view(), upstream.view(), options, true);
    REQUIRE(result && result->bias);
    expect(result->input.view(), {1,2,3,3}, {0,0,0,0,3,0,0,0,0,0,0,0,0,-4,0,0,0,0});
    expect(result->weights.view(), {2,1,2,2}, {0,0,0,15,0,0,0,56});
    expect(result->bias->view(), {2}, {3,4});
}
void batch_and_empty_outputs() {
    auto input = tensor_test::make({2,1,1,1}, {2,5});
    auto weights = tensor_test::make({1,1,1,1}, {3});
    auto upstream = tensor_test::make({2,1,1,1}, {2,4});
    auto result = conv2d_backward(input.view(), weights.view(), upstream.view(), {}, true);
    REQUIRE(result && result->bias);
    expect(result->input.view(), {2,1,1,1}, {6,12});
    expect(result->weights.view(), {1,1,1,1}, {24});
    expect(result->bias->view(), {1}, {6});
    auto tiny = tensor_test::make({1,1,1,1}, {2});
    auto large_kernel = tensor_test::make({1,1,2,2}, {1,2,3,4});
    auto empty = Tensor::allocate(DType::f32, {1,1,0,0});
    REQUIRE(empty);
    result = conv2d_backward(tiny.view(), large_kernel.view(), empty->view(), {}, true);
    REQUIRE(result && result->bias);
    expect(result->input.view(), {1,1,1,1}, {0});
    expect(result->weights.view(), {1,1,2,2}, {0,0,0,0});
    expect(result->bias->view(), {1}, {0});
}
void bias_reduction_precision() {
    auto x=tensor_test::make({1,1,1,3},{0,0,0}),w=tensor_test::make({1,1,1,1},{0});
    auto seed=tensor_test::make({1,1,1,3},{1e10f,1,-1e10f});
    auto r=conv2d_backward(x.view(),w.view(),seed.view(),{},true);
    REQUIRE(r&&r->bias);
    expect(r->bias->view(),{1},{1});
    const float max=std::numeric_limits<float>::max();
    auto high=tensor_test::make({1,1,1,3},{max,max,-max});
    r=conv2d_backward(x.view(),w.view(),high.view(),{},true);
    REQUIRE(r&&r->bias); REQUIRE(tensor_test::at(r->bias->view(),{0})==max);
    auto overflow=tensor_test::make({1,1,1,3},{max,max,0});
    REQUIRE(!conv2d_backward(x.view(),w.view(),overflow.view(),{},true));
    auto no_bias=conv2d_backward(x.view(),w.view(),overflow.view(),{},false);
    REQUIRE(no_bias&&!no_bias->bias);
}
void explicit_errors_and_cancellation() {
    auto input = tensor_test::make({1,1,2,2}, {1,2,3,4});
    auto weights = tensor_test::make({1,1,1,1}, {2});
    auto wrong = tensor_test::make({1}, {1});
    auto result = conv2d_backward(input.view(), weights.view(), wrong.view());
    REQUIRE(!result && result.error().code == ErrorCode::incompatible_shape);
    auto integer = Tensor::allocate(DType::i32, input.shape());
    REQUIRE(integer);
    result = conv2d_backward(integer->view(), weights.view(), input.view());
    REQUIRE(!result && result.error().code == ErrorCode::dtype);
    Conv2DOptions invalid;
    invalid.groups = 0;
    REQUIRE(!conv2d_backward(input.view(), weights.view(), input.view(), invalid));
    TensorView short_view{input.layout(), input.view().storage.first(1)};
    result = conv2d_backward(short_view, weights.view(), input.view());
    REQUIRE(!result && result.error().code == ErrorCode::bounds);
    std::stop_source stop;
    stop.request_stop();
    result = conv2d_backward(input.view(), weights.view(), input.view(), {}, true, stop.get_token());
    REQUIRE(!result && result.error().code == ErrorCode::cancelled);
}

void extreme_weighted_gradients() {
    const float hi=std::numeric_limits<float>::max();
    // A single input contributes to three output channels; the dX weighted
    // products overflow in F32 intermediates but cancel to a finite residual.
    auto input=tensor_test::make({1,1,1,1},{1});
    auto weights=tensor_test::make({3,1,1,1},{2,1,2});
    auto seeds=tensor_test::make({1,3,1,1},{hi,1,-hi});
    auto result=conv2d_backward(input.view(),weights.view(),seeds.view());
    REQUIRE(result);expect(result->input.view(),{1,1,1,1},{1});
    // Actual convolution with three output positions, shared kernel, and
    // strided extreme seed provides dW and db residuals.
    auto x=tensor_test::make({1,1,1,3},{2,2,2});
    auto w=tensor_test::make({1,1,1,1},{1});
    auto forward=conv2d(x.view(),w.view());REQUIRE(forward);
    expect(forward->view(),{1,1,1,3},{2,2,2});
    auto backing=tensor_test::make({1,1,1,6},{hi,99,1,99,-hi,99});
    TensorView g=backing.view();g.layout.shape[3]=3;g.layout.strides[3]*=2;
    auto grads=conv2d_backward(x.view(),w.view(),g,{},true);REQUIRE(grads&&grads->bias);
    expect(grads->weights.view(),{1,1,1,1},{2});expect(grads->bias->view(),{1},{1});
    REQUIRE(tensor_test::at(grads->input.view(),{0,0,0,1})==1);
    REQUIRE(grads->input.view().storage.data()!=g.storage.data());
    REQUIRE(write_f32(backing.view(),Shape{0,0,0,2},99));
    expect(grads->weights.view(),{1,1,1,1},{2});expect(grads->bias->view(),{1},{1});
    std::puts("instrumentation: actual strided convolution forward/backward retains finite dX,dW,db residuals and independent result storage");
}
} // namespace

int main() {
    strided_operands_and_weighted_upstream();
    grouped_strided_dilated_and_asymmetric_padding();
    batch_and_empty_outputs();
    explicit_errors_and_cancellation();
    bias_reduction_precision();
    extreme_weighted_gradients();
}
