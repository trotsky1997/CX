// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/cosine_similarity_backward.hpp>
#include <cx/tensor/distance.hpp>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <source_location>
#include <initializer_list>
#include <limits>
#include <utility>

using namespace cx::tensor;

namespace {

void require(bool condition,std::source_location location=std::source_location::current()) {
    if(!condition){std::fprintf(stderr,"%s:%u\n",location.file_name(),location.line());std::abort();}
}

Tensor make_tensor(Shape shape, std::initializer_list<float> values) {
    auto result = Tensor::allocate(DType::f32, shape);
    require(result.has_value());
    auto count = elements(shape);
    require(count.has_value() && *count == values.size());
    auto view = result->view();
    std::size_t i = 0;
    for (float value : values) {
        auto status = write_f32(view, index_from_linear(shape, i++), value);
        require(status.has_value());
    }
    return std::move(*result);
}

void expect_values(Tensor& tensor, const Shape& shape, std::initializer_list<float> values) {
    require(tensor.shape() == shape);
    auto count = elements(shape);
    require(count.has_value() && *count == values.size());
    std::size_t i = 0;
    for (float expected : values) {
        auto actual = read_f32(tensor.view(), index_from_linear(shape, i++));
        require(actual.has_value());
        if (std::isnan(expected)) require(std::isnan(*actual));
        else require(std::abs(*actual - expected) < 1e-5f);
    }
}

void test_broadcast_and_axis() {
    // Axis 1 has length 2. Both inputs broadcast on different outer axes.
    auto a = make_tensor({2, 2, 1}, {1, 0, 0, 1});
    auto b = make_tensor({1, 2, 2}, {0, 1, 1, 0});
    auto upstream = make_tensor({2, 1, 2}, {1, 2, 3, 4});
    auto result = cosine_similarity_backward(a.view(), b.view(), upstream.view(), -2, true);
    require(result.has_value());
    expect_values(result->first, {2, 2, 1}, {0, 1, 4, 0});
    expect_values(result->second, {1, 2, 2}, {1, 0, 0, 4});
}

void test_reduction_axis_broadcast() {
    auto a = make_tensor({1}, {2});
    auto b = make_tensor({2}, {1, 3});
    auto upstream = make_tensor({}, {2});
    auto result = cosine_similarity_backward(a.view(), b.view(), upstream.view());
    require(result.has_value());
    // Scaling the repeated scalar leaves cosine unchanged.
    expect_values(result->first, {1}, {0});
    const float scale = std::sqrt(2.0f) / std::sqrt(10.0f);
    expect_values(result->second, {2}, {scale * 0.6f, -scale * 0.2f});
}

void test_epsilon_and_nan() {
    auto a = make_tensor({2, 2}, {0, 0, 1, 0});
    auto b = make_tensor({2, 2}, {1, 2, 0, 1});
    auto upstream = make_tensor({2}, {1, 2});
    auto result = cosine_similarity_backward(a.view(), b.view(), upstream.view(), -1, false, 1.0);
    require(result.has_value());
    expect_values(result->first, {2, 2}, {0, 0, 0, 0});
    expect_values(result->second, {2, 2}, {0, 0, 0, 0});
    const float nan = std::numeric_limits<float>::quiet_NaN();
    auto n = make_tensor({2}, {nan, 1});
    auto z = make_tensor({2}, {0, 0});
    auto scalar = make_tensor({}, {1});
    auto propagated = cosine_similarity_backward(n.view(), z.view(), scalar.view());
    require(propagated.has_value());
    expect_values(propagated->first, {2}, {nan, nan});
    expect_values(propagated->second, {2}, {nan, nan});
}

void test_validation_and_empty() {
    auto a = make_tensor({2}, {1, 2});
    auto scalar = make_tensor({}, {1});
    auto wrong = make_tensor({1}, {1});
    auto axis = cosine_similarity_backward(a.view(), a.view(), scalar.view(), 1);
    require(!axis && axis.error().code == ErrorCode::invalid_axis);
    auto shape = cosine_similarity_backward(a.view(), a.view(), wrong.view());
    require(!shape && shape.error().code == ErrorCode::incompatible_shape);
    auto epsilon = cosine_similarity_backward(a.view(), a.view(), scalar.view(), -1, false, -1);
    require(!epsilon && epsilon.error().code == ErrorCode::invalid_data);
    auto infinite = cosine_similarity_backward(a.view(), a.view(), scalar.view(), -1, false,
                                               std::numeric_limits<double>::infinity());
    require(!infinite && infinite.error().code == ErrorCode::invalid_data);
    auto scalar_axis = cosine_similarity_backward(scalar.view(), scalar.view(), scalar.view());
    require(!scalar_axis && scalar_axis.error().code == ErrorCode::invalid_axis);
    auto empty = make_tensor({0}, {});
    auto result = cosine_similarity_backward(empty.view(), empty.view(), scalar.view());
    require(result.has_value());
    expect_values(result->first, {0}, {});
    expect_values(result->second, {0}, {});
}

void test_finite_difference() {
    auto a = make_tensor({3}, {0.5f, -1.0f, 2.0f});
    auto b = make_tensor({3}, {1.0f, 0.25f, -0.5f});
    auto upstream = make_tensor({}, {1});
    auto result = cosine_similarity_backward(a.view(), b.view(), upstream.view());
    require(result.has_value());
    constexpr float step = 0.001f;
    for (int side = 0; side < 2; ++side) {
        for (std::size_t i = 0; i < 3; ++i) {
            auto view = side == 0 ? a.view() : b.view();
            Shape index{i};
            auto original = read_f32(view, index);
            require(original.has_value());
            require(write_f32(view, index, *original + step).has_value());
            auto plus = cosine_similarity(a.view(), b.view());
            require(plus.has_value());
            auto high = read_f32(plus->view(), Shape{});
            require(high.has_value());
            require(write_f32(view, index, *original - step).has_value());
            auto minus = cosine_similarity(a.view(), b.view());
            require(minus.has_value());
            auto low = read_f32(minus->view(), Shape{});
            require(low.has_value());
            require(write_f32(view, index, *original).has_value());
            auto analytic = read_f32(side == 0 ? result->first.view() : result->second.view(), index);
            require(analytic.has_value());
            require(std::abs((*high - *low) / (2 * step) - *analytic) < 0.0002f);
        }
    }
}

void test_broadcast_cancellation() {
    auto lhs=make_tensor({1,2},{1,0});
    auto rhs=make_tensor({3,2},{0,1,0,1,0,1});
    const float big=std::numeric_limits<float>::max();
    auto seed=make_tensor({3},{big,1,-big});
    auto grad=cosine_similarity_backward(lhs.view(),rhs.view(),seed.view());
    require(grad.has_value());
    expect_values(grad->first,{1,2},{0,1});
    expect_values(grad->second,{3,2},{big,0,1,0,-big,0});
    auto reversed=cosine_similarity_backward(rhs.view(),lhs.view(),seed.view());
    require(reversed.has_value());
    expect_values(reversed->second,{1,2},{0,1});
    require(write_f32(seed.view(),Shape{1},2).has_value());
    expect_values(grad->first,{1,2},{0,1});
}

} // namespace

int main() {
    test_broadcast_and_axis();
    test_reduction_axis_broadcast();
    test_epsilon_and_nan();
    test_validation_and_empty();
    test_finite_difference();
    test_broadcast_cancellation();
}
