// SPDX-License-Identifier: Apache-2.0
#include "cx/tensor/label_smoothed_cross_entropy.hpp"
#include <array>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <stop_token>

using namespace cx::tensor;

namespace {
void require(bool condition) {
    if (!condition) std::abort();
}
void near(float actual, double expected, double tolerance = 1e-5) {
    require(std::abs(static_cast<double>(actual) - expected) <= tolerance);
}
float at(TensorView view, const Shape& index) {
    auto value = read_f32(view, index);
    require(value.has_value());
    return *value;
}
void put(Tensor& tensor, const Shape& index, float value) {
    require(write_f32(tensor.view(), index, value).has_value());
}
}

int main() {
    auto logits = Tensor::zeros(DType::f32, Shape{2, 3});
    require(logits.has_value());
    put(*logits, {0, 0}, 1001);
    put(*logits, {0, 1}, 1000);
    put(*logits, {0, 2}, 999);
    std::array<std::size_t, 2> labels{0, 1};
    auto plain = cross_entropy(logits->view(), labels);
    auto zero = label_smoothed_cross_entropy(logits->view(), labels);
    require(plain.has_value() && zero.has_value());
    near(zero->value, plain->value);
    for (std::size_t r = 0; r < 2; ++r)
        for (std::size_t c = 0; c < 3; ++c)
            near(at(zero->gradient.view(), {r,c}), at(plain->gradient.view(), {r,c}));

    LabelSmoothedCrossEntropyOptions options;
    options.smoothing = 0.3f;
    std::array<std::optional<std::size_t>, 2> missing{0, std::nullopt};
    auto smoothed = label_smoothed_cross_entropy(logits->view(), missing, options);
    require(smoothed.has_value());
    const double z = 1 + std::exp(-1.0) + std::exp(-2.0);
    near(smoothed->value, std::log(z) + 0.3);
    for (std::size_t c = 0; c < 3; ++c) {
        near(at(smoothed->gradient.view(), {0,c}), std::exp(-static_cast<double>(c))/z - (c == 0 ? 0.8 : 0.1));
        near(at(smoothed->gradient.view(), {1,c}), 0);
    }
    // Central differences on the included row.
    for (std::size_t c = 0; c < 3; ++c) {
        const float original = at(logits->view(), {0,c});
        put(*logits, {0,c}, original + 0.0625f);
        auto plus = label_smoothed_cross_entropy(logits->view(), missing, options);
        put(*logits, {0,c}, original - 0.0625f);
        auto minus = label_smoothed_cross_entropy(logits->view(), missing, options);
        put(*logits, {0,c}, original);
        require(plus.has_value() && minus.has_value());
        near((plus->value - minus->value)/0.125f, at(smoothed->gradient.view(), {0,c}), 0.001);
    }
    options.cross_entropy.ignored_id = 99;
    labels = {0, 99};
    auto ignored = label_smoothed_cross_entropy(logits->view(), labels, options);
    require(ignored.has_value());
    near(ignored->value, smoothed->value);
    labels = {99, 99};
    require(!label_smoothed_cross_entropy(logits->view(), labels, options));
    options.cross_entropy.empty_policy = EmptyLossPolicy::zero;
    auto empty = label_smoothed_cross_entropy(logits->view(), labels, options);
    require(empty.has_value());
    near(empty->value, 0);
    near(at(empty->gradient.view(), {0,1}), 0);

    labels = {0, 3};
    require(!label_smoothed_cross_entropy(logits->view(), labels, options));
    require(!label_smoothed_cross_entropy(logits->view(), std::span<const std::size_t>(labels.data(), 1), options));
    labels = {0, 1};
    options.smoothing = -0.1f;
    require(!label_smoothed_cross_entropy(logits->view(), labels, options));
    options.smoothing = std::numeric_limits<float>::quiet_NaN();
    require(!label_smoothed_cross_entropy(logits->view(), labels, options));
    options.smoothing = 1;
    options.class_axis = 2;
    require(!label_smoothed_cross_entropy(logits->view(), labels, options));
    options.class_axis = 1;
    put(*logits, {1,2}, std::numeric_limits<float>::infinity());
    require(!label_smoothed_cross_entropy(logits->view(), labels, options));
    put(*logits, {1,2}, 0);
    std::stop_source stop;
    stop.request_stop();
    options.stop = stop.get_token();
    require(!label_smoothed_cross_entropy(logits->view(), labels, options));
    return 0;
}
