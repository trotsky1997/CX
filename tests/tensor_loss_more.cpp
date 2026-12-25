// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/tensor/loss_more.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <utility>

using namespace cx::tensor;

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

template<class T>
T take(Result<T> result) {
    if (!result) {
        std::cerr << "Unexpected error: " << result.error().message << '\n';
        std::exit(1);
    }
    return std::move(*result);
}

void close_to(float actual, float expected, float tolerance = 1e-6f) {
    if (!std::isfinite(actual) || std::abs(actual-expected)>tolerance) std::cerr.precision(10), std::cerr << "actual " << actual << ", expected " << expected << "\n";
    require(std::isfinite(actual) && std::abs(actual - expected) <= tolerance,
            "Unexpected numeric result");
}

Tensor make_tensor(Shape shape, std::initializer_list<float> values) {
    auto tensor = take(Tensor::allocate(DType::f32, shape));
    require(take(elements(shape)) == values.size(), "Incorrect test tensor size");
    std::size_t i = 0;
    for (float value : values) {
        auto status = write_f32(tensor.view(), index_from_linear(shape, i++), value);
        require(status.has_value(), "Tensor write failed");
    }
    return tensor;
}

float at(const Tensor& tensor, std::size_t i) {
    return take(read_f32(tensor.view(), index_from_linear(tensor.shape(), i)));
}

void test_bce() {
    auto logits = make_tensor({5}, {-1000.0f, 1000.0f, -1000.0f, 1000.0f, 0.0f});
    auto target = make_tensor({5}, {0.0f, 1.0f, 1.0f, 0.0f, 0.25f});
    auto result = take(mean_bce_with_logits(logits.view(), target.view()));
    close_to(result.value, static_cast<float>((2000.0 + std::log(2.0)) / 5.0), 3e-5f);
    close_to(at(result.gradient, 0), 0.0f);
    close_to(at(result.gradient, 1), 0.0f);
    close_to(at(result.gradient, 2), -0.2f);
    close_to(at(result.gradient, 3), 0.2f);
    close_to(at(result.gradient, 4), 0.05f);

    auto confident = make_tensor({2}, {30.0f, -30.0f});
    auto correct = make_tensor({2}, {1.0f, 0.0f});
    auto small = take(mean_bce_with_logits(confident.view(), correct.view()));
    require(small.value > 0.0f, "Stable BCE lost small loss");
    require(at(small.gradient, 0) < 0.0f && at(small.gradient, 1) > 0.0f,
            "Stable BCE lost small gradient");
    auto invalid = make_tensor({5}, {0, 1, 0, 1, 1.01f});
    auto rejected = mean_bce_with_logits(logits.view(), invalid.view());
    require(!rejected && rejected.error().code == ErrorCode::invalid_data, "BCE target accepted");
}

void test_huber_and_mae() {
    auto p = make_tensor({5}, {-3, -1, 0, 0.5f, 4});
    auto t = make_tensor({5}, {0, 0, 0, 0, 0});
    auto huber = take(mean_huber_loss(p.view(), t.view(), 1.0f));
    close_to(huber.value, (2.5f + 0.5f + 0.125f + 3.5f) / 5.0f);
    const float hg[] = {-0.2f, -0.2f, 0, 0.1f, 0.2f};
    for (std::size_t i = 0; i < 5; ++i) close_to(at(huber.gradient, i), hg[i]);
    auto mae = take(mean_absolute_error(p.view(), t.view()));
    close_to(mae.value, 8.5f / 5.0f);
    const float ag[] = {-0.2f, -0.2f, 0, 0.2f, 0.2f};
    for (std::size_t i = 0; i < 5; ++i) close_to(at(mae.gradient, i), ag[i]);
    auto bad_delta = mean_huber_loss(p.view(), t.view(), 0.0f);
    require(!bad_delta && bad_delta.error().code == ErrorCode::invalid_data, "Zero delta accepted");
    require(!mean_huber_loss(p.view(), t.view(), -1.0f), "Negative delta accepted");
    require(!mean_huber_loss(p.view(), t.view(), std::numeric_limits<float>::infinity()),
            "Infinite delta accepted");
    require(!mean_huber_loss(p.view(), t.view(), std::numeric_limits<float>::quiet_NaN()),
            "NaN delta accepted");
}

void test_strides() {
    auto p = make_tensor({2, 3}, {1, 2, 3, 4, 5, 6});
    auto t = make_tensor({3, 2}, {0, 0, 0, 0, 0, 0});
    auto pv = static_cast<TensorView>(p.view());
    const Shape permutation{1, 0};
    pv.layout = take(transpose(pv.layout, permutation));
    auto result = take(mean_absolute_error(pv, t.view()));
    close_to(result.value, 3.5f);
    require(result.gradient.shape() == Shape({3, 2}), "Gradient shape incorrect");
    for (std::size_t i = 0; i < 6; ++i) close_to(at(result.gradient, i), 1.0f / 6.0f);

    auto sv = static_cast<TensorView>(p.view());
    sv.layout = take(slice(sv.layout, 1, 1, 3));
    auto st = make_tensor({2, 2}, {0, 0, 0, 0});
    auto sliced = take(mean_huber_loss(sv, st.view(), 2.0f));
    close_to(sliced.value, (2.0f + 4.0f + 8.0f + 10.0f) / 4.0f);
    for (std::size_t i = 0; i < 4; ++i) close_to(at(sliced.gradient, i), 0.5f);
}

void test_errors_and_empty() {
    auto p = make_tensor({2}, {1, 2});
    auto wrong = make_tensor({1}, {0});
    auto mismatch = mean_absolute_error(p.view(), wrong.view());
    require(!mismatch && mismatch.error().code == ErrorCode::incompatible_shape, "Shape mismatch accepted");
    auto nonfinite = make_tensor({2}, {0, std::numeric_limits<float>::quiet_NaN()});
    auto rejected = mean_huber_loss(p.view(), nonfinite.view(), 1.0f);
    require(!rejected && rejected.error().code == ErrorCode::invalid_data, "NaN accepted");
    auto inf = make_tensor({2}, {0, std::numeric_limits<float>::infinity()});
    require(!mean_bce_with_logits(inf.view(), p.view()), "Infinity accepted");
    require(!mean_absolute_error(inf.view(), p.view()), "Infinity accepted by MAE");
    auto empty = take(Tensor::allocate(DType::f32, {0, 3}));
    auto fail = mean_absolute_error(empty.view(), empty.view());
    require(!fail && fail.error().code == ErrorCode::invalid_shape, "Empty input accepted by default");
    MeanLossOptions options;
    options.empty_policy = EmptyLossPolicy::zero;
    auto zero = take(mean_bce_with_logits(empty.view(), empty.view(), options));
    close_to(zero.value, 0.0f);
    require(zero.gradient.shape() == Shape({0, 3}), "Empty gradient shape incorrect");
    options.empty_policy = static_cast<EmptyLossPolicy>(99);
    require(!mean_absolute_error(empty.view(), empty.view(), options), "Unknown policy accepted");

    const float maximum = std::numeric_limits<float>::max();
    auto high = make_tensor({1}, {maximum});
    auto low = make_tensor({1}, {-maximum});
    auto overflow = mean_absolute_error(high.view(), low.view());
    require(!overflow && overflow.error().code == ErrorCode::overflow, "MAE overflow accepted");
    auto linear = take(mean_huber_loss(high.view(), low.view(), 0.25f));
    require(std::isfinite(linear.value), "Huber failed on large finite inputs");
    close_to(at(linear.gradient, 0), 0.25f);
}

} // namespace

int main() {
    test_bce();
    test_huber_and_mae();
    test_strides();
    test_errors_and_empty();
    return 0;
}
