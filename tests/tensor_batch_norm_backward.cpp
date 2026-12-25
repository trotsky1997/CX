// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/batch_norm_backward.hpp>
#include <cx/tensor/batch_norm.hpp>
#include <cstdio>

#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <span>
#include <limits>

using namespace cx::tensor;

namespace {

Tensor make_tensor(Shape shape, std::span<const float> values) {
    auto result = Tensor::allocate(DType::f32, std::move(shape));
    assert(result);
    std::size_t linear = 0;
    for (std::size_t i = 0; i < values.size(); ++i) {
        auto index = index_from_linear(result->shape(), linear++);
        auto written = write_f32(result->view(), index, values[i]);
        assert(written);
    }
    return std::move(*result);
}

void near(float actual, float expected) {
    assert(std::abs(actual - expected) < 1e-5f);
}

void training_backward_small_tensor() {
    const std::array<float, 4> xv{1.0f, 3.0f, 2.0f, 6.0f};
    const std::array<float, 4> dyv{1.0f, 2.0f, 3.0f, 4.0f};
    const std::array<float, 2> gv{2.0f, 0.5f};
    auto x = make_tensor({2, 2}, xv);
    auto dy = make_tensor({2, 2}, dyv);
    auto gamma = make_tensor({2}, gv);
    auto result = batch_norm_training_backward(x.view(), dy.view(), gamma.view(), 0.0f, 1);
    assert(result);
    const std::array<float, 4> expected_dx{0,0,0,0};
    const std::array<float, 2> expected_dg{2,2};
    const std::array<float, 2> expected_db{4.0f, 6.0f};
    for (std::size_t i = 0; i < expected_dx.size(); ++i) {
        auto index = index_from_linear(result->input_gradient.shape(), i);
        auto got = read_f32(result->input_gradient.view(), index);
        assert(got); near(*got, expected_dx[i]);
    }
    for (std::size_t i = 0; i < 2; ++i) {
        const std::size_t index[] = {i};
        auto dg = read_f32(result->scale_gradient.view(), index);
        auto db = read_f32(result->bias_gradient.view(), index);
        assert(dg && db); near(*dg, expected_dg[i]); near(*db, expected_db[i]);
    }
}

void inference_backward_small_tensor() {
    const std::array<float, 4> xv{0.0f, 2.0f, 4.0f, 6.0f};
    const std::array<float, 4> dyv{1.0f, 2.0f, 3.0f, 4.0f};
    const std::array<float, 2> gv{2.0f, 3.0f};
    const std::array<float, 2> mv{1.0f, 2.0f};
    const std::array<float, 2> vv{4.0f, 9.0f};
    auto x = make_tensor({2, 2}, xv);
    auto dy = make_tensor({2, 2}, dyv);
    auto gamma = make_tensor({2}, gv);
    auto mean = make_tensor({2}, mv);
    auto variance = make_tensor({2}, vv);
    auto result = batch_norm_inference_backward(x.view(), dy.view(), gamma.view(),
                                                mean.view(), variance.view(), 0.0f, 1);
    assert(result);
    const std::array<float, 4> expected_dx{1.0f, 2.0f, 3.0f, 4.0f};
    const std::array<float, 2> expected_dg{4,16.0f/3.0f};
    const std::array<float, 2> expected_db{4.0f, 6.0f};
    for (std::size_t i = 0; i < expected_dx.size(); ++i) {
        auto index = index_from_linear(result->input_gradient.shape(), i);
        auto got = read_f32(result->input_gradient.view(), index);
        assert(got); near(*got, expected_dx[i]);
    }
    for (std::size_t i = 0; i < 2; ++i) {
        const std::size_t index[] = {i};
        auto dg = read_f32(result->scale_gradient.view(), index);
        auto db = read_f32(result->bias_gradient.view(), index);
        assert(dg && db); near(*dg, expected_dg[i]); near(*db, expected_db[i]);
    }
}

void parameter_overflow() {
    const std::array<float,2> x{0,0}, dy{std::numeric_limits<float>::max(),std::numeric_limits<float>::max()};
    const std::array<float,1> one{1}, zero{0};
    auto a=make_tensor({2,1},x), g=make_tensor({2,1},dy);
    auto scale=make_tensor({1},zero), mean=make_tensor({1},zero), var=make_tensor({1},one);
    auto fail=batch_norm_inference_backward(a.view(),g.view(),scale.view(),mean.view(),var.view(),0,1);
    assert(!fail && fail.error().code==ErrorCode::overflow);
}


void test_weighted_channel_residual() {
    const float hi=std::numeric_limits<float>::max();
    auto seed=make_tensor({3,1},std::array<float,3>{hi,1,-hi});
    auto input=make_tensor({3,1},std::array<float,3>{1,1,1});
    auto scale=make_tensor({1},std::array<float,1>{.5f});
    auto bias=make_tensor({1},std::array<float,1>{0});
    auto mean=make_tensor({1},std::array<float,1>{0});
    auto variance=make_tensor({1},std::array<float,1>{1});
    auto training=batch_norm_training_backward(input.view(),seed.view(),scale.view(),1,1);
    assert(training);
    near(*read_f32(training->input_gradient.view(),Shape{1,0}),1.f/3);
    near(*read_f32(training->bias_gradient.view(),Shape{0}),1);
    auto inference=batch_norm_inference_backward(input.view(),seed.view(),scale.view(),mean.view(),variance.view(),0,1);
    assert(inference);
    near(*read_f32(inference->scale_gradient.view(),Shape{0}),1);
    near(*read_f32(inference->bias_gradient.view(),Shape{0}),1);
    // Actual forward training/inference plus strided seed and owner probe.
    auto forward_train=batch_norm_training(input.view(),scale.view(),bias.view(),1);
    auto forward_infer=batch_norm_inference(input.view(),scale.view(),bias.view(),mean.view(),variance.view(),0);
    assert(forward_train&&forward_infer);
    near(*read_f32(forward_train->output.view(),Shape{1,0}),0);
    near(*read_f32(forward_infer->view(),Shape{1,0}),.5f);
    auto backing=make_tensor({3,2},std::array<float,6>{hi,99,1,99,-hi,99});
    TensorView strided=backing.view();strided.layout.shape[1]=1;
    auto a=batch_norm_training_backward(input.view(),strided,scale.view(),1,1);
    auto b=batch_norm_inference_backward(input.view(),strided,scale.view(),mean.view(),variance.view(),0,1);
    assert(a&&b);
    near(*read_f32(a->input_gradient.view(),Shape{1,0}),1.f/3);
    near(*read_f32(a->bias_gradient.view(),Shape{0}),1);
    near(*read_f32(b->scale_gradient.view(),Shape{0}),1);
    near(*read_f32(b->bias_gradient.view(),Shape{0}),1);
    assert(b->input_gradient.view().storage.data()!=strided.storage.data());
    assert(write_f32(backing.view(),Shape{1,0},99));
    near(*read_f32(b->scale_gradient.view(),Shape{0}),1);
    near(*read_f32(a->bias_gradient.view(),Shape{0}),1);
    std::puts("instrumentation: actual training/inference BatchNorm forward and strided weighted VJPs retain shared channel residual and independent gradient");
}
void test_channel_mean_residual() {
    auto owner=make_tensor({3,2},std::array<float,6>{1e19f,99,1,99,-1e19f,99});
    TensorView v=owner.view();v.layout.shape[1]=1;
    auto seed=make_tensor({3,1},std::array<float,3>{0,1,0});
    auto scale=make_tensor({1},std::array<float,1>{1}),bias=make_tensor({1},std::array<float,1>{0});
    auto f=batch_norm_training(v,scale.view(),bias.view(),0);
    auto b=batch_norm_training_backward(v,seed.view(),scale.view(),0,1);
    assert(f&&b);
    const double expected=(2./3)/std::sqrt(2./3*static_cast<double>(1e19f)*1e19f);
    assert(*read_f32(f->mean.view(),Shape{0})==1.f/3);
    assert(std::abs(*read_f32(f->output.view(),Shape{1,0})/expected-1)<1e-6);
    assert(std::abs(*read_f32(b->scale_gradient.view(),Shape{0})/expected-1)<1e-6);
    assert(*read_f32(b->bias_gradient.view(),Shape{0})==1);
    assert(write_f32(owner.view(),Shape{1,0},99));
    assert(std::abs(*read_f32(b->scale_gradient.view(),Shape{0})/expected-1)<1e-6);
    assert(*read_f32(f->mean.view(),Shape{0})==1.f/3);
    std::puts("instrumentation: actual strided BatchNorm training statistics and scale VJP preserve opposite-sample mean residual and independent ownership");
}
} // namespace

int main() {
    training_backward_small_tensor();
    inference_backward_small_tensor();
    parameter_overflow();
    test_weighted_channel_residual();
    test_channel_mean_residual();
}
