// SPDX-License-Identifier: Apache-2.0
#include "cx/tensor/log_softmax_backward.hpp"
#include "cx/tensor/log_softmax.hpp"
#include <cmath>
#include <array>
#include <cstdlib>
#include <cstdio>
#include <source_location>
#include <initializer_list>
#include <limits>
#include <stop_token>

namespace {
using namespace cx::tensor;

void require(bool condition,std::source_location location=std::source_location::current()) {
    if(!condition){std::fprintf(stderr,"%s:%u\n",location.file_name(),location.line());std::abort();}
}

Tensor make_tensor(const Shape& shape, std::initializer_list<float> values) {
    auto t = Tensor::allocate(DType::f32, shape);
    require(t.has_value());
    auto count = elements(shape);
    require(count.has_value() && *count == values.size());
    std::size_t i = 0;
    for (float value : values) {
        auto r = write_f32(t->view(), index_from_linear(shape, i++), value);
        require(r.has_value());
    }
    return std::move(*t);
}

float get(TensorView t, const Shape& index) {
    auto value = read_f32(t, index);
    require(value.has_value());
    return *value;
}

void near(float actual, double expected, double tolerance = 1e-6) {
    require(std::abs(static_cast<double>(actual) - expected) <= tolerance);
}

void test_middle_axis() {
    auto x = make_tensor({2, 3, 2}, {0, 2, 1, 1, 2, 0, 3, 0, 3, 0, 3, 0});
    auto dy = make_tensor({2, 3, 2}, {1, 2, 3, 4, 5, 6, -2, 1, 0, 2, 5, 3});
    auto y = log_softmax(x.view(), 1);
    require(y.has_value());
    auto dx = log_softmax_backward(y->view(), dy.view(), 1);
    require(dx.has_value());
    auto result = dx->view();
    require(result.layout.shape == x.view().layout.shape);
    for (std::size_t row = 0; row < 2; ++row) {
        for (std::size_t col = 0; col < 2; ++col) {
            double sum = 0.0;
            for (std::size_t k = 0; k < 3; ++k) sum += get(dy.view(), {row, k, col});
            double gradient_sum = 0.0;
            for (std::size_t k = 0; k < 3; ++k) {
                Shape index{row, k, col};
                double expected = get(dy.view(), index) -
                    std::exp(static_cast<double>(get(y->view(), index))) * sum;
                float actual = get(result, index);
                near(actual, expected);
                gradient_sum += actual;
            }
            near(static_cast<float>(gradient_sum), 0.0, 2e-6);
        }
    }
}

void test_finite_difference() {
    auto x = make_tensor({2, 3}, {0.2f, -0.7f, 1.1f, 2.0f, -1.0f, 0.4f});
    auto dy = make_tensor({2, 3}, {0.3f, -1.2f, 2.0f, -0.5f, 0.9f, 1.1f});
    auto y = log_softmax(x.view(), 1);
    require(y.has_value());
    auto dx = log_softmax_backward(y->view(), dy.view(), 1);
    require(dx.has_value());
    constexpr float epsilon = 0.001f;
    for (std::size_t i = 0; i < 6; ++i) {
        Shape index = index_from_linear(x.view().layout.shape, i);
        float original = get(x.view(), index);
        auto loss = [&](float value) {
            require(write_f32(x.view(), index, value).has_value());
            auto out = log_softmax(x.view(), 1);
            require(out.has_value());
            double total = 0.0;
            for (std::size_t j = 0; j < 6; ++j) {
                Shape at = index_from_linear(x.view().layout.shape, j);
                total += static_cast<double>(get(out->view(), at)) * get(dy.view(), at);
            }
            return total;
        };
        double plus = loss(original + epsilon);
        double minus = loss(original - epsilon);
        require(write_f32(x.view(), index, original).has_value());
        near(get(dx->view(), index), (plus - minus) / (2.0 * epsilon), 3e-4);
    }
}

void test_strided_views() {
    auto y_storage = make_tensor({3, 2}, {-0.7f, -1.4f, -1.2f, -0.5f, -1.6f, -1.9f});
    auto g_storage = make_tensor({3, 2}, {1, 2, 3, 4, 5, 6});
    // Transpose the borrowed layouts. Strides are measured in bytes.
    auto y = y_storage.view();
    auto g = g_storage.view();
    y.layout.shape = {2, 3};
    g.layout.shape = {2, 3};
    y.layout.strides = {sizeof(float), 2 * sizeof(float)};
    g.layout.strides = {sizeof(float), 2 * sizeof(float)};
    auto dx = log_softmax_backward(y, g, 1);
    require(dx.has_value());
    for (std::size_t row = 0; row < 2; ++row) {
        double sum = 0;
        for (std::size_t k = 0; k < 3; ++k) sum += get(g, {row, k});
        for (std::size_t k = 0; k < 3; ++k)
            near(get(dx->view(), {row, k}), get(g, {row, k}) -
                std::exp(static_cast<double>(get(y, {row, k}))) * sum);
    }
}

void test_empty_and_errors() {
    auto empty = make_tensor({2, 0, 3}, {});
    auto result = log_softmax_backward(empty.view(), empty.view(), 1);
    require(result.has_value());
    require(result->view().layout.shape == empty.view().layout.shape);
    auto other_axis = log_softmax_backward(empty.view(), empty.view(), 2);
    require(other_axis.has_value());
    require(!log_softmax_backward(empty.view(), empty.view(), 3).has_value());
    auto a = make_tensor({2}, {0, 0});
    auto b = make_tensor({1, 2}, {1, 2});
    require(!log_softmax_backward(a.view(), b.view(), 0).has_value());
    auto scalar = make_tensor({}, {0});
    require(!log_softmax_backward(scalar.view(), scalar.view(), 0).has_value());
    std::stop_source source;
    source.request_stop();
    auto cancelled = log_softmax_backward(a.view(), a.view(), 0, default_max_bytes, source.get_token());
    require(!cancelled.has_value() && cancelled.error().code == ErrorCode::cancelled);
    auto cancelled_empty = log_softmax_backward(empty.view(), empty.view(), 1, default_max_bytes, source.get_token());
    require(!cancelled_empty.has_value() && cancelled_empty.error().code == ErrorCode::cancelled);
    require(!log_softmax_backward(a.view(), a.view(), 0, 1).has_value());
}

void test_infinities_and_nan() {
    const float inf = std::numeric_limits<float>::infinity();
    auto x = make_tensor({2, 3}, {inf, 0, inf, -inf, -inf, -inf});
    auto dy = make_tensor({2, 3}, {1, 2, 3, 2, 4, 6});
    auto y = log_softmax(x.view(), 1);
    require(y.has_value());
    auto dx = log_softmax_backward(y->view(), dy.view(), 1);
    require(dx.has_value());
    const double expected[] = {-2, 2, 0, -2, 0, 2};
    for (std::size_t i = 0; i < 6; ++i)
        near(get(dx->view(), index_from_linear({2, 3}, i)), expected[i]);
    auto nan_y = make_tensor({2}, {std::numeric_limits<float>::quiet_NaN(), 0});
    auto g = make_tensor({2}, {1, 2});
    auto nan_dx = log_softmax_backward(nan_y.view(), g.view(), 0);
    require(nan_dx.has_value());
    require(std::isnan(get(nan_dx->view(), {0})));
    near(get(nan_dx->view(), {1}), -1);
}

void test_weighted_cancellation_and_ownership() {
    const float hi=std::numeric_limits<float>::max(), inf=std::numeric_limits<float>::infinity();
    auto uniform=make_tensor({3},{0,0,0});
    auto y=log_softmax(uniform.view(),0);require(y.has_value());
    auto g=make_tensor({3},{hi,1,-hi});
    auto dx=log_softmax_backward(y->view(),g.view(),0);require(dx.has_value());
    near(get(dx->view(),{1}),2.0/3.0);
    auto nonfinite=make_tensor({3},{inf,1,-inf});
    auto nan=log_softmax_backward(y->view(),nonfinite.view(),0);require(nan.has_value());
    for(std::size_t i=0;i<3;++i)require(std::isnan(get(nan->view(),{i})));
    auto positive=make_tensor({3},{inf,1,2});
    auto signed_inf=log_softmax_backward(y->view(),positive.view(),0);require(signed_inf.has_value());
    require(std::isnan(get(signed_inf->view(),{0}))&&get(signed_inf->view(),{1})==-inf);
    // Actual forward/backward with independently strided logits and seeds.
    auto logits=make_tensor({3,2},{0,0,0,0,0,0});
    auto seeds=make_tensor({3,2},{hi,-hi,1,2,-hi,hi});
    auto strides=transpose(logits.layout(),std::array<std::size_t,2>{1,0});require(strides.has_value());
    auto seed_strides=transpose(seeds.layout(),std::array<std::size_t,2>{1,0});require(seed_strides.has_value());
    auto forward=log_softmax({*strides,logits.view().storage},1);require(forward.has_value());
    auto backward=log_softmax_backward(forward->view(),{*seed_strides,seeds.view().storage},1,24);require(backward.has_value());
    near(get(backward->view(),{0,1}),2.0/3.0);
    near(get(backward->view(),{1,1}),4.0/3.0);
    require(backward->view().storage.data()!=seeds.view().storage.data());
    require(backward->view().storage.data()!=forward->view().storage.data());
    auto too_small=log_softmax_backward(forward->view(),{*seed_strides,seeds.view().storage},1,23);
    require(!too_small&&too_small.error().code==ErrorCode::allocation);
    require(write_f32(seeds.view(),Shape{1,0},99).has_value());
    require(write_f32(forward->view(),Shape{0,1},99).has_value());
    near(get(backward->view(),{0,1}),2.0/3.0);
    std::puts("instrumentation: actual strided log-softmax forward/backward retained weighted residual and owned gradient after source mutation");
}
} // namespace

int main() {
    test_middle_axis();
    test_finite_difference();
    test_strided_views();
    test_empty_and_errors();
    test_infinities_and_nan();
    test_weighted_cancellation_and_ownership();
}
