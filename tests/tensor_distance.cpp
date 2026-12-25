// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/distance.hpp>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <span>
#include <utility>

using namespace cx::tensor;

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "tensor_distance: %s\n", message);
        std::abort();
    }
}

Tensor make_tensor(Shape shape, std::span<const float> values) {
    auto tensor = Tensor::allocate(DType::f32, shape);
    require(tensor.has_value(), "allocation failed");
    auto count = elements(shape);
    require(count && *count == values.size(), "fixture size mismatch");
    auto view = tensor->view();
    for (std::size_t i = 0; i < values.size(); ++i) {
        auto status = write_f32(view, index_from_linear(shape, i), values[i]);
        require(status.has_value(), "fixture write failed");
    }
    return std::move(*tensor);
}

void expect_value(const Tensor& tensor, Shape index, float expected, float tolerance = 1e-5f) {
    auto value = read_f32(tensor.view(), index);
    require(value.has_value(), "read failed");
    require(std::abs(*value - expected) <= tolerance, "unexpected value");
}

void test_broadcast_and_metrics() {
    const float av[] = {1, -2, 3, -4, 0, 2};
    const float bv[] = {-1, 2, 0};
    auto a = make_tensor({2, 3}, av);
    auto b = make_tensor({1, 3}, bv);
    auto d = dot(a.view(), b.view());
    auto l1 = l1_distance(a.view(), b.view(), -1, true);
    auto l2 = l2_distance(a.view(), b.view());
    auto c = cosine_similarity(a.view(), b.view());
    require(d && l1 && l2 && c, "metric failed");
    require(d->shape() == Shape{2}, "dot shape");
    require(l1->shape() == Shape({2, 1}), "keep_dims shape");
    expect_value(*d, {0}, -5);
    expect_value(*d, {1}, 4);
    expect_value(*l1, {0, 0}, 9);
    expect_value(*l1, {1, 0}, 7);
    expect_value(*l2, {0}, std::sqrt(29.0f));
    expect_value(*l2, {1}, std::sqrt(17.0f));
    expect_value(*c, {0}, -5.0f / std::sqrt(70.0f));
    expect_value(*c, {1}, 4.0f / std::sqrt(100.0f));
}

void test_views_and_axis() {
    const float values[] = {1, 2, 3, 4, 5, 6};
    const float ones[] = {1, 1, 1};
    auto a = make_tensor({2, 3}, values);
    auto b = make_tensor({3, 1}, ones);
    const std::size_t permutation[] = {1, 0};
    auto transposed = transpose(a.layout(), permutation);
    require(transposed.has_value(), "transpose failed");
    TensorView view{*transposed, a.view().storage};
    auto result = dot(view, b.view(), 0);
    require(result.has_value(), "strided broadcast failed");
    require(result->shape() == Shape{2}, "axis output shape");
    expect_value(*result, {0}, 6);
    expect_value(*result, {1}, 15);

    auto sliced = slice(a.layout(), 1, 1, 3);
    require(sliced.has_value(), "slice failed");
    const float pair[] = {1, 1};
    auto weights = make_tensor({2}, pair);
    auto sums = dot(TensorView{*sliced, a.view().storage}, weights.view());
    require(sums.has_value(), "sliced dot failed");
    expect_value(*sums, {0}, 5);
    expect_value(*sums, {1}, 11);
}

void test_zero_and_epsilon() {
    const float zero[] = {0, 0};
    const float small[] = {0.03f, 0.04f};
    const float negative[] = {-3, -4};
    auto z = make_tensor({2}, zero);
    auto s = make_tensor({2}, small);
    auto n = make_tensor({2}, negative);
    auto c = cosine_similarity(z.view(), n.view());
    auto opposite = cosine_similarity(s.view(), n.view());
    auto threshold = cosine_similarity(s.view(), n.view(), -1, false, 0.1);
    require(c && opposite && threshold, "cosine failed");
    require(c->shape().empty(), "scalar output shape");
    expect_value(*c, {}, 0);
    expect_value(*opposite, {}, -1);
    expect_value(*threshold, {}, 0);

    auto empty = Tensor::allocate(DType::f32, {2, 0});
    require(empty.has_value(), "empty allocation failed");
    auto empty_dot = dot(empty->view(), empty->view());
    auto empty_cos = cosine_similarity(empty->view(), empty->view());
    require(empty_dot && empty_cos, "empty reduction failed");
    expect_value(*empty_dot, {0}, 0);
    expect_value(*empty_cos, {1}, 0);
}

void test_errors_and_nan() {
    const float values[] = {1, 2, 3};
    auto a = make_tensor({3}, values);
    auto bad_axis = dot(a.view(), a.view(), 1);
    auto negative_axis = l1_distance(a.view(), a.view(), -2);
    require(!bad_axis && bad_axis.error().code == ErrorCode::invalid_axis, "invalid positive axis");
    require(!negative_axis && negative_axis.error().code == ErrorCode::invalid_axis, "invalid negative axis");
    auto invalid_epsilon = cosine_similarity(a.view(), a.view(), -1, false, -1.0);
    require(!invalid_epsilon && invalid_epsilon.error().code == ErrorCode::invalid_data, "invalid epsilon");
    auto incompatible = Tensor::allocate(DType::f32, {2});
    require(incompatible.has_value(), "allocation failed");
    auto mismatch = l2_distance(a.view(), incompatible->view());
    require(!mismatch && mismatch.error().code == ErrorCode::incompatible_shape, "shape mismatch");
    auto integer = Tensor::allocate(DType::i32, {3});
    require(integer.has_value(), "allocation failed");
    auto wrong_type = dot(a.view(), integer->view());
    require(!wrong_type && wrong_type.error().code == ErrorCode::dtype, "dtype mismatch");
    const float nan_values[] = {std::numeric_limits<float>::quiet_NaN(), 0, 0};
    const float zeros[] = {0, 0, 0};
    auto nan = make_tensor({3}, nan_values);
    auto zero = make_tensor({3}, zeros);
    auto result = cosine_similarity(nan.view(), zero.view());
    require(result.has_value(), "NaN cosine failed");
    auto value = read_f32(result->view(), {});
    require(value && std::isnan(*value), "NaN did not propagate");
}

} // namespace

int main() {
    test_broadcast_and_metrics();
    test_views_and_axis();
    test_zero_and_epsilon();
    test_errors_and_nan();
    return 0;
}
