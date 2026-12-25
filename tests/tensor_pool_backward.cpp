// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/pool_backward.hpp>
#include <array>
#include <cmath>
#include <limits>
#include <stop_token>

namespace {
using namespace cx::tensor;
void expect(TensorView value, const Shape& shape, std::initializer_list<float> expected) {
    REQUIRE(value.shape() == shape && elements(shape).value() == expected.size());
    std::size_t i = 0;
    for (float scalar : expected) {
        auto actual = read_f32(value, index_from_linear(shape, i++));
        REQUIRE(actual && tensor_test::near(*actual, scalar));
    }
}
Pool2dOptions kernel_two() {
    Pool2dOptions options;
    options.kernel_h = options.kernel_w = 2;
    return options;
}
void overlapping_maxima_with_strided_views() {
    auto input_storage = tensor_test::make({1,1,3,3}, {1,4,7,2,9,8,3,6,5});
    auto gradient_storage = tensor_test::make({1,1,2,2}, {1,3,2,4});
    const std::array<std::size_t,4> permutation{0,1,3,2};
    auto input_layout = transpose(input_storage.layout(), permutation);
    auto gradient_layout = transpose(gradient_storage.layout(), permutation);
    REQUIRE(input_layout && gradient_layout);
    TensorView input{*input_layout, input_storage.view().storage};
    TensorView gradient{*gradient_layout, gradient_storage.view().storage};
    auto result = max_pool2d_backward(input, gradient, kernel_two());
    REQUIRE(result);
    expect(result->view(), {1,1,3,3}, {0,0,0,0,10,0,0,0,0});
    REQUIRE(write_f32(result->view(), Shape{0,0,1,1}, 0));
    REQUIRE(tensor_test::at(input, {0,0,1,1}) == 9);
}
void first_ties_infinities_and_padding() {
    auto input = tensor_test::make({1,1,2,2}, {5,5,5,5});
    auto upstream = tensor_test::make({1,1,1,1}, {4});
    auto result = max_pool2d_backward(input.view(), upstream.view(), kernel_two());
    REQUIRE(result);
    expect(result->view(), {1,1,2,2}, {4,0,0,0});
    const auto negative_infinity = -std::numeric_limits<float>::infinity();
    input = tensor_test::make({1,1,2,2}, {negative_infinity,negative_infinity,negative_infinity,negative_infinity});
    result = max_pool2d_backward(input.view(), upstream.view(), kernel_two());
    REQUIRE(result);
    expect(result->view(), {1,1,2,2}, {4,0,0,0});
    input = tensor_test::make({1,1,2,2}, {-1,-2,-3,-4});
    auto weighted = tensor_test::make({1,1,2,2}, {1,2,3,4});
    auto padded = kernel_two();
    padded.padding_top = padded.padding_left = 1;
    result = max_pool2d_backward(input.view(), weighted.view(), padded);
    REQUIRE(result);
    expect(result->view(), {1,1,2,2}, {10,0,0,0});
}
void average_valid_and_full_kernel_divisors() {
    auto input = tensor_test::make({1,1,2,2}, {1,2,3,4});
    auto gradient = tensor_test::make({1,1,2,2}, {1,2,3,4});
    auto options = kernel_two();
    options.padding_top = options.padding_left = 1;
    auto result = average_pool2d_backward(input.view(), gradient.view(), options);
    REQUIRE(result);
    expect(result->view(), {1,1,2,2}, {4.5f,2,2.5f,1});
    options.count_include_pad = false;
    result = average_pool2d_backward(input.view(), gradient.view(), options);
    REQUIRE(result);
    expect(result->view(), {1,1,2,2}, {4.5f,2,2.5f,1});
    options.count_include_pad = true;
    result = average_pool2d_backward(input.view(), gradient.view(), options);
    REQUIRE(result);
    expect(result->view(), {1,1,2,2}, {2.5f,1.5f,1.75f,1});
}
void batches_channels_and_empty_outputs() {
    auto input = tensor_test::make({2,2,1,1}, {1,2,3,4});
    auto gradient = tensor_test::make({2,2,1,1}, {4,3,2,1});
    auto maximum = max_pool2d_backward(input.view(), gradient.view());
    auto average = average_pool2d_backward(input.view(), gradient.view());
    REQUIRE(maximum && average);
    expect(maximum->view(), {2,2,1,1}, {4,3,2,1});
    expect(average->view(), {2,2,1,1}, {4,3,2,1});
    auto small = tensor_test::make({1,1,1,1}, {9});
    auto empty = Tensor::allocate(DType::f32, {1,1,0,0});
    REQUIRE(empty);
    maximum = max_pool2d_backward(small.view(), empty->view(), kernel_two());
    average = average_pool2d_backward(small.view(), empty->view(), kernel_two());
    REQUIRE(maximum && average);
    expect(maximum->view(), {1,1,1,1}, {0});
    expect(average->view(), {1,1,1,1}, {0});
}
void nan_and_invalid_requests_have_explicit_errors() {
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    auto input = tensor_test::make({1,1,2,2}, {1,nan,3,4});
    auto gradient = tensor_test::make({1,1,1,1}, {1});
    auto forward = max_pool2d(input.view(), kernel_two());
    REQUIRE(forward && std::isnan(tensor_test::at(forward->view(), {0,0,0,0})));
    auto result = max_pool2d_backward(input.view(), gradient.view(), kernel_two());
    REQUIRE(!result && result.error().code == ErrorCode::unsupported);
    auto wrong = tensor_test::make({1}, {1});
    result = average_pool2d_backward(input.view(), wrong.view(), kernel_two());
    REQUIRE(!result && result.error().code == ErrorCode::incompatible_shape);
    auto invalid = kernel_two();
    invalid.kernel_h = 0;
    REQUIRE(!max_pool2d_backward(input.view(), gradient.view(), invalid));
    invalid = {};
    invalid.padding_top = 3;
    REQUIRE(!average_pool2d_backward(input.view(), gradient.view(), invalid));
    auto integer = Tensor::allocate(DType::i32, input.shape());
    REQUIRE(integer);
    result = average_pool2d_backward(integer->view(), gradient.view(), kernel_two());
    REQUIRE(!result && result.error().code == ErrorCode::dtype);
    std::stop_source cancellation;
    cancellation.request_stop();
    result = max_pool2d_backward(input.view(), gradient.view(), kernel_two(), cancellation.get_token());
    REQUIRE(!result && result.error().code == ErrorCode::cancelled);
}
void overlapping_residual_precision() {
    auto input=tensor_test::make({1,1,1,5},{0,1,9,1,0});
    const float large=std::numeric_limits<float>::max();
    auto seed=tensor_test::make({1,1,1,3},{large,1,-large});
    Pool2dOptions options;options.kernel_h=1;options.kernel_w=3;
    auto max_grad=max_pool2d_backward(input.view(),seed.view(),options);
    auto avg_grad=average_pool2d_backward(input.view(),seed.view(),options);
    REQUIRE(max_grad && avg_grad);
    expect(max_grad->view(),{1,1,1,5},{0,0,1,0,0});
    REQUIRE(tensor_test::at(avg_grad->view(),{0,0,0,2})==1.0f/3.0f);
    REQUIRE(write_f32(seed.view(),Shape{0,0,0,1},7));
    REQUIRE(tensor_test::at(max_grad->view(),{0,0,0,2})==1);
    REQUIRE(tensor_test::at(avg_grad->view(),{0,0,0,2})==1.0f/3.0f);
}
} // namespace

int main() {
    overlapping_maxima_with_strided_views();
    first_ties_infinities_and_padding();
    average_valid_and_full_kernel_divisors();
    batches_channels_and_empty_outputs();
    nan_and_invalid_requests_have_explicit_errors();
    overlapping_residual_precision();
}
