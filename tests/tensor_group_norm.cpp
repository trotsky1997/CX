// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/group_norm.hpp>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <limits>
#include <utility>

using namespace cx::tensor;

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::abort();
    }
}

Tensor make_tensor(Shape shape, std::initializer_list<float> values) {
    auto tensor = Tensor::allocate(DType::f32, shape);
    require(static_cast<bool>(tensor), "Tensor allocation failed");
    auto count = elements(shape);
    require(static_cast<bool>(count) && *count == values.size(), "Incorrect fixture size");
    std::size_t i = 0;
    for (float value : values) {
        auto index = index_from_linear(shape, i++);
        auto written = write_f32(tensor->view(), index, value);
        require(static_cast<bool>(written), "Tensor write failed");
    }
    return std::move(*tensor);
}

TensorView borrow(const Tensor& tensor) { return tensor.view(); }

void expect_values(const Tensor& tensor, std::initializer_list<float> expected) {
    auto count = elements(tensor.shape());
    require(static_cast<bool>(count) && *count == expected.size(), "Output size mismatch");
    require(tensor.dtype() == DType::f32, "Output dtype mismatch");
    std::size_t i = 0;
    for (float value : expected) {
        auto index = index_from_linear(tensor.shape(), i++);
        auto actual = read_f32(tensor.view(), index);
        require(static_cast<bool>(actual), "Tensor read failed");
        require(std::fabs(*actual - value) < 1e-5f, "Output value mismatch");
    }
}

void test_group_norm() {
    auto input = make_tensor({2, 4, 1, 2}, {1, 3, 5, 7, 10, 12, 14, 16,
                                          2, 4, 6, 8, 20, 22, 24, 26});
    auto scale = make_tensor({4}, {1, 2, 1, 2});
    auto bias = make_tensor({4}, {0, 1, 2, 3});
    auto result = group_norm(borrow(input), 2, borrow(scale), borrow(bias), 0);
    require(static_cast<bool>(result), "Group normalization failed");
    require(result->shape() == input.shape(), "Group output shape mismatch");
    const float a = 1.0f / std::sqrt(5.0f);
    expect_values(*result, {-3*a, -a, 1+2*a, 1+6*a, 2-3*a, 2-a, 3+2*a, 3+6*a,
                           -3*a, -a, 1+2*a, 1+6*a, 2-3*a, 2-a, 3+2*a, 3+6*a});
    expect_values(input, {1, 3, 5, 7, 10, 12, 14, 16, 2, 4, 6, 8, 20, 22, 24, 26});
    auto constant = make_tensor({1, 4, 1, 1}, {5, 5, 5, 5});
    auto stable = group_norm(borrow(constant), 4, borrow(scale), borrow(bias), 1e-5f);
    require(static_cast<bool>(stable), "Constant group failed");
    expect_values(*stable, {0, 1, 2, 3});
    require(!group_norm(borrow(constant), 4, borrow(scale), borrow(bias), 0),
            "Zero denominator should fail");
}

void test_batch_norm() {
    auto input = make_tensor({2, 2, 1, 2}, {1, 3, 4, 8, 5, 7, 0, 4});
    auto scale = make_tensor({2}, {2, 3});
    auto bias = make_tensor({2}, {1, -1});
    auto mean = make_tensor({2}, {2, 4});
    auto variance = make_tensor({2}, {4, 16});
    auto result = batch_norm(borrow(input), borrow(scale), borrow(bias),
                             borrow(mean), borrow(variance), 0);
    require(static_cast<bool>(result), "Batch normalization failed");
    require(result->shape() == input.shape(), "Batch output shape mismatch");
    expect_values(*result, {0, 2, -1, 2, 4, 6, -4, -1});
    auto zero_variance = make_tensor({2}, {0, 0});
    auto stable = batch_norm(borrow(input), borrow(scale), borrow(bias),
                             borrow(mean), borrow(zero_variance), 4);
    require(static_cast<bool>(stable), "Epsilon stabilization failed");
    expect_values(*stable, {0, 2, -1, 5, 4, 6, -7, -1});
}

void test_errors_and_empty() {
    auto input = make_tensor({1, 2, 1, 2}, {1, 2, 3, 4});
    auto ones = make_tensor({2}, {1, 1});
    auto zeros = make_tensor({2}, {0, 0});
    auto wrong = make_tensor({1}, {1});
    auto negative = make_tensor({2}, {1, -1});
    auto nan = make_tensor({1, 2, 1, 1}, {1, std::numeric_limits<float>::quiet_NaN()});
    auto infinity = make_tensor({2}, {1, std::numeric_limits<float>::infinity()});
    require(!group_norm(borrow(input), 0, borrow(ones), borrow(zeros), 0), "Zero groups accepted");
    require(!group_norm(borrow(input), 3, borrow(ones), borrow(zeros), 0), "Invalid groups accepted");
    require(!group_norm(borrow(input), 1, borrow(wrong), borrow(zeros), 0), "Wrong scale accepted");
    require(!group_norm(borrow(ones), 1, borrow(ones), borrow(zeros), 0), "Wrong rank accepted");
    require(!group_norm(borrow(input), 1, borrow(ones), borrow(zeros), -1), "Negative epsilon accepted");
    require(!group_norm(borrow(nan), 1, borrow(ones), borrow(zeros), 1), "NaN input accepted");
    require(!batch_norm(borrow(input), borrow(ones), borrow(zeros), borrow(zeros), borrow(negative), 1),
            "Negative variance accepted");
    require(!batch_norm(borrow(input), borrow(ones), borrow(zeros), borrow(zeros), borrow(zeros), 0),
            "Zero denominator accepted");
    require(!batch_norm(borrow(input), borrow(ones), borrow(zeros), borrow(infinity), borrow(ones), 1),
            "Infinite mean accepted");
    require(!batch_norm(borrow(input), borrow(ones), borrow(zeros), borrow(zeros), borrow(ones),
                        std::numeric_limits<float>::quiet_NaN()), "NaN epsilon accepted");
    auto empty = make_tensor({0, 2, 3, 4}, {});
    auto group = group_norm(borrow(empty), 1, borrow(ones), borrow(zeros), 0);
    require(static_cast<bool>(group), "Empty group normalization failed");
    require(group->shape() == empty.shape(), "Empty group shape mismatch");
    auto batch = batch_norm(borrow(empty), borrow(ones), borrow(zeros), borrow(zeros), borrow(zeros), 0);
    require(static_cast<bool>(batch), "Empty batch normalization failed");
    require(batch->shape() == empty.shape(), "Empty batch shape mismatch");
    require(!group_norm(borrow(empty), 1, borrow(wrong), borrow(zeros), 0),
            "Empty input bypassed parameter validation");
}

} // namespace

int main() {
    test_group_norm();
    test_batch_norm();
    test_errors_and_empty();
    auto x=make_tensor({1,1,1,3},{1e19f,1,-1e19f});
    auto scale=make_tensor({1},{1e19f}),bias=make_tensor({1},{0});
    auto y=group_norm(borrow(x),1,borrow(scale),borrow(bias),0);
    require(static_cast<bool>(y),"Group residual failed");
    auto middle=read_f32(y->view(),Shape{0,0,0,1});
    require(middle&&std::abs(*middle-std::sqrt(2./3))<1e-6,"Mean residual incorrect");
}
