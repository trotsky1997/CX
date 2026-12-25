// SPDX-License-Identifier: Apache-2.0
#include "cx/tensor/label_smoothed_cross_entropy.hpp"
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstdio>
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

    // Zero smoothing must retain exactly the same confident-tail loss and
    // selected gradient as ordinary CE, not round both to zero.
    auto confident=Tensor::zeros(DType::f32,{1,2});require(confident.has_value());
    put(*confident,{0,1},-40);
    const std::array<std::size_t,1> target{0};
    auto ce=cross_entropy(confident->view(),target);
    auto ls=label_smoothed_cross_entropy(confident->view(),target);
    require(ce&&ls&&ls->value>0);
    require(ls->value==ce->value);
    require(at(ls->gradient.view(),{0,0})==at(ce->gradient.view(),{0,0}));
    require(at(ls->gradient.view(),{0,0})<0);
    // Actual strided non-last class-axis use, one ignored row and extremely
    // small label smoothing. Uniform smoothing mass must survive inside
    // the selected derivative even when 1-smoothing rounds to one.
    auto backing=Tensor::zeros(DType::f32,{2,4});require(backing.has_value());
    put(*backing,{1,0},-40);put(*backing,{1,2},-40);
    TensorView strided=backing->view();strided.layout.shape[1]=2;strided.layout.strides[1]*=2;
    LabelSmoothedCrossEntropyOptions precise;
    precise.class_axis=0;precise.smoothing=1e-20f;precise.cross_entropy.ignored_id=99;
    const std::array<std::size_t,2> tail_targets{0,99};
    auto exact=label_smoothed_cross_entropy(strided,tail_targets,precise);require(exact.has_value());
    const double exponential=std::exp(-40.0),uniform=precise.smoothing/2.0;
    const double expected_loss=std::log1p(exponential)+40*uniform;
    const double expected_grad=uniform-exponential/(1+exponential);
    require(std::abs(exact->value/expected_loss-1)<1e-6);
    require(std::abs(at(exact->gradient.view(),{0,0})/expected_grad-1)<1e-6);
    require(std::abs(at(exact->gradient.view(),{1,0})/-expected_grad-1)<1e-6);
    require(at(exact->gradient.view(),{0,1})==0&&at(exact->gradient.view(),{1,1})==0);
    require(exact->gradient.view().storage.data()!=strided.storage.data());
    put(*backing,{1,0},99);
    require(std::abs(at(exact->gradient.view(),{0,0})/expected_grad-1)<1e-6);
    std::puts("instrumentation: actual strided class-axis smoothed CE retains tiny target/other gradient, ignored zeros and independent owner");
    return 0;
}
