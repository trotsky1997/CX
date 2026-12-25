// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/convolution_transpose_backward.hpp>
#include <cassert>
#include <cmath>
#include <initializer_list>
#include <stop_token>
#include <limits>
#include <cstdio>

using namespace cx::tensor;

namespace {

Tensor make_tensor(Shape shape, std::initializer_list<float> values) {
    auto t = Tensor::allocate(DType::f32, shape);
    assert(t);
    std::size_t i = 0;
    for (float value : values) {
        auto index = index_from_linear(shape, i++);
        auto status = write_f32(t->view(), index, value);
        assert(status);
    }
    return std::move(*t);
}

float at(TensorView t, std::initializer_list<std::size_t> index) {
    auto value = read_f32(t, std::span<const std::size_t>(index.begin(), index.size()));
    assert(value);
    return *value;
}

void near(float actual, float expected, float tolerance = 1e-5f) {
    assert(std::fabs(actual - expected) <= tolerance);
}

ConvTranspose2DOptions unit_options() {
    ConvTranspose2DOptions o{};
    o.stride = {1, 1};
    o.dilation = {1, 1};
    o.padding = {0, 0, 0, 0};
    o.output_padding = {0, 0};
    o.groups = 1;
    return o;
}

// Scalar objective used for independent central differences.
float objective(TensorView x, TensorView w, TensorView g,
                const ConvTranspose2DOptions& o, std::optional<TensorView> bias = {}) {
    auto y = conv_transpose2d(x, w, o, bias);
    assert(y);
    float sum = 0;
    const auto& shape = y->shape();
    for (std::size_t n = 0; n < shape[0]; ++n)
    for (std::size_t c = 0; c < shape[1]; ++c)
    for (std::size_t h = 0; h < shape[2]; ++h)
    for (std::size_t v = 0; v < shape[3]; ++v)
        sum += at(y->view(), {n,c,h,v}) * at(g, {n,c,h,v});
    return sum;
}

void test_overlap() {
    auto x = make_tensor({1,1,2,2}, {1,2,3,4});
    auto w = make_tensor({1,1,2,2}, {1,2,3,4});
    auto g = make_tensor({1,1,3,3}, {1,2,3,4,5,6,7,8,9});
    auto o = unit_options();
    auto r = conv_transpose2d_backward(x.view(), w.view(), g.view(), o, true);
    assert(r && r->bias);
    assert(r->input.shape() == x.shape());
    assert(r->weights.shape() == w.shape());
    assert(r->bias->shape() == Shape{1});
    const float expected[] = {37,47,67,77};
    for (std::size_t i = 0; i < 4; ++i) {
        near(at(r->input.view(), {0,0,i/2,i%2}), expected[i]);
        near(at(r->weights.view(), {0,0,i/2,i%2}), expected[i]);
    }
    near(at(r->bias->view(), {0}), 45);
    auto without_bias = conv_transpose2d_backward(x.view(), w.view(), g.view(), o);
    assert(without_bias && !without_bias->bias);
}

void test_grouped_strided_differences() {
    // Slice every other width element from a larger allocation.
    auto backing = make_tensor({1,2,2,4},
        {1,90,2,90,3,90,4,90,5,90,6,90,7,90,8,90});
    TensorView x = backing.view();
    x.layout.shape[3] = 2;
    x.layout.strides[3] *= 2;
    auto w = make_tensor({2,1,2,2}, {1,-1,2,1, -2,1,1,3});
    auto o = unit_options();
    o.groups = 2;
    o.stride = {2,2};
    o.dilation = {2,1};
    o.padding = {1,0,0,1};
    o.output_padding = {1,1};
    auto shape = conv_transpose2d_shape(x.shape(), w.shape(), o);
    assert(shape);
    assert((*shape == Shape{1,2,5,4}));
    // Use a strided output gradient as well.
    auto gb = Tensor::allocate(DType::f32, {1,2,5,8});
    assert(gb);
    for (std::size_t c = 0; c < 2; ++c)
    for (std::size_t h = 0; h < 5; ++h)
    for (std::size_t v = 0; v < 4; ++v) {
        Shape index{0,c,h,2*v};
        auto status = write_f32(gb->view(), index, float(int(c*20+h*4+v)%9-4));
        assert(status);
    }
    TensorView g = gb->view();
    g.layout.shape[3] = 4;
    g.layout.strides[3] *= 2;
    auto r = conv_transpose2d_backward(x, w.view(), g, o, true);
    assert(r && r->bias);
    constexpr float epsilon = 0.125f;
    // Perturb the original backing tensor at the locations used by x.
    for (std::size_t c = 0; c < 2; ++c)
    for (std::size_t h = 0; h < 2; ++h)
    for (std::size_t v = 0; v < 2; ++v) {
        Shape index{0,c,h,2*v};
        float original = at(x, {0,c,h,v});
        auto status = write_f32(backing.view(), index, original + epsilon);
        assert(status);
        float plus = objective(x, w.view(), g, o);
        status = write_f32(backing.view(), index, original - epsilon);
        assert(status);
        float minus = objective(x, w.view(), g, o);
        status = write_f32(backing.view(), index, original);
        assert(status);
        near(at(r->input.view(), {0,c,h,v}), (plus-minus)/(2*epsilon), 0.002f);
    }
    for (std::size_t c = 0; c < 2; ++c)
    for (std::size_t h = 0; h < 2; ++h)
    for (std::size_t v = 0; v < 2; ++v) {
        Shape index{c,0,h,v};
        float original = at(w.view(), {c,0,h,v});
        auto status = write_f32(w.view(), index, original + epsilon);
        assert(status);
        float plus = objective(x, w.view(), g, o);
        status = write_f32(w.view(), index, original - epsilon);
        assert(status);
        float minus = objective(x, w.view(), g, o);
        status = write_f32(w.view(), index, original);
        assert(status);
        near(at(r->weights.view(), {c,0,h,v}), (plus-minus)/(2*epsilon), 0.002f);
    }
    auto bias = make_tensor({2}, {0,0});
    for (std::size_t c = 0; c < 2; ++c) {
        Shape index{c};
        auto status = write_f32(bias.view(), index, epsilon);
        assert(status);
        float plus = objective(x, w.view(), g, o, TensorView(bias.view()));
        status = write_f32(bias.view(), index, -epsilon);
        assert(status);
        float minus = objective(x, w.view(), g, o, TensorView(bias.view()));
        status = write_f32(bias.view(), index, 0);
        assert(status);
        near(at(r->bias->view(), {c}), (plus-minus)/(2*epsilon), 0.002f);
    }
}

void test_bias_accumulation() {
    auto x = make_tensor({1,1,1,3}, {0,0,0});
    auto w = make_tensor({1,1,1,1}, {0});
    auto g = make_tensor({1,1,1,3}, {1e10f,1,-1e10f});
    auto r = conv_transpose2d_backward(x.view(), w.view(), g.view(), unit_options(), true);
    assert(r && r->bias && at(r->bias->view(), {0}) == 1);
    const float max = std::numeric_limits<float>::max();
    auto high = make_tensor({1,1,1,3}, {max,max,-max});
    r = conv_transpose2d_backward(x.view(), w.view(), high.view(), unit_options(), true);
    assert(r && r->bias && at(r->bias->view(), {0}) == max);
    auto overflow = make_tensor({1,1,1,3}, {max,max,0});
    auto failed = conv_transpose2d_backward(x.view(), w.view(), overflow.view(), unit_options(), true);
    assert(!failed && failed.error().code == ErrorCode::overflow);
}

void test_errors_and_empty() {
    auto x = make_tensor({1,1,1,1}, {2});
    auto w = make_tensor({1,1,1,1}, {3});
    auto g = make_tensor({1,1,1,1}, {4});
    auto o = unit_options();
    auto r = conv_transpose2d_backward(x.view(), w.view(), g.view(), o, true);
    assert(r && r->bias);
    near(at(r->input.view(), {0,0,0,0}), 12);
    near(at(r->weights.view(), {0,0,0,0}), 8);
    near(at(r->bias->view(), {0}), 4);
    auto wrong = make_tensor({1,1,1,2}, {1,2});
    assert(!conv_transpose2d_backward(x.view(), w.view(), wrong.view(), o));
    auto invalid = g.view();
    invalid.storage = invalid.storage.first(0);
    assert(!conv_transpose2d_backward(x.view(), w.view(), invalid, o));
    o.groups = 2;
    assert(!conv_transpose2d_backward(x.view(), w.view(), g.view(), o));
    o = unit_options();
    o.output_padding = {1,0};
    assert(!conv_transpose2d_backward(x.view(), w.view(), g.view(), o));
    o = unit_options();
    o.max_bytes = 0;
    assert(!conv_transpose2d_backward(x.view(), w.view(), g.view(), o));
    o = unit_options();
    std::stop_source source;
    source.request_stop();
    assert(!conv_transpose2d_backward(x.view(), w.view(), g.view(), o, true, source.get_token()));

    auto empty_x = Tensor::allocate(DType::f32, {0,1,2,2});
    auto empty_g = Tensor::allocate(DType::f32, {0,1,2,2});
    assert(empty_x && empty_g);
    auto empty = conv_transpose2d_backward(empty_x->view(), w.view(), empty_g->view(), o, true);
    assert(empty && empty->bias);
    near(at(empty->weights.view(), {0,0,0,0}), 0);
    near(at(empty->bias->view(), {0}), 0);
}


void test_extreme_weighted_gradients() {
    const float hi=std::numeric_limits<float>::max();
    auto x=make_tensor({1,1,1,1},{1});
    auto w=make_tensor({1,1,1,3},{2,1,2});
    auto g=make_tensor({1,1,1,3},{hi,1,-hi});
    auto result=conv_transpose2d_backward(x.view(),w.view(),g.view(),unit_options(),true);
    assert(result&&result->bias);
    assert(at(result->input.view(),{0,0,0,0})==1);
    assert(at(result->bias->view(),{0})==1);
    // Actual forward -> strided weighted VJP. Three input positions share
    // one weight, with finite individual products exceeding F32.
    auto xs=make_tensor({1,1,1,3},{2,2,2});
    auto ws=make_tensor({1,1,1,1},{1});
    auto o=unit_options();o.max_bytes=12;
    auto forward=conv_transpose2d(xs.view(),ws.view(),o);assert(forward);
    assert(at(forward->view(),{0,0,0,1})==2);
    auto backing=make_tensor({1,1,1,6},{hi,99,1,99,-hi,99});
    TensorView upstream=backing.view();upstream.layout.shape[3]=3;upstream.layout.strides[3]*=2;
    auto grad=conv_transpose2d_backward(xs.view(),ws.view(),upstream,o,true);
    assert(grad&&grad->bias);
    assert(at(grad->weights.view(),{0,0,0,0})==2);
    assert(at(grad->bias->view(),{0})==1);
    assert(at(grad->input.view(),{0,0,0,1})==1);
    auto short_o=o;short_o.max_bytes=11;
    auto short_budget=conv_transpose2d_backward(xs.view(),ws.view(),upstream,short_o,true);
    assert(!short_budget&&short_budget.error().code==ErrorCode::allocation);
    assert(grad->input.view().storage.data()!=upstream.storage.data());
    assert(write_f32(backing.view(),Shape{0,0,0,2},99));
    assert(at(grad->weights.view(),{0,0,0,0})==2&&at(grad->bias->view(),{0})==1);
    std::puts("instrumentation: actual strided transposed-conv forward/VJP retains finite dx,dw,db residuals and exact result budget/ownership");
}
} // namespace

int main() {
    test_overlap();
    test_grouped_strided_differences();
    test_errors_and_empty();
    test_bias_accumulation();
    test_extreme_weighted_gradients();
}
