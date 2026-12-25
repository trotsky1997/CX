// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/group_norm_backward.hpp>
#include <cassert>
#include <cstdio>
#include <cmath>
#include <limits>
#include <stop_token>
#include <utility>

using namespace cx::tensor;

namespace {

Tensor make_tensor(Shape shape) {
    auto result = Tensor::allocate(DType::f32, std::move(shape));
    assert(result);
    return std::move(*result);
}

void put(Tensor& tensor, Shape index, float value) {
    auto result = write_f32(tensor.view(), index, value);
    assert(result);
}

float get(TensorView tensor, Shape index) {
    auto result = read_f32(tensor, index);
    assert(result);
    return *result;
}

void near(double actual, double expected, double tolerance = 1e-5) {
    assert(std::abs(actual - expected) <= tolerance);
}

double loss(TensorView x, TensorView dy, std::size_t groups,
            TensorView scale, TensorView bias, float epsilon) {
    auto y = group_norm(x, groups, scale, bias, epsilon);
    assert(y);
    double total = 0;
    const auto& s = x.shape();
    for (std::size_t n = 0; n < s[0]; ++n)
        for (std::size_t c = 0; c < s[1]; ++c)
            for (std::size_t h = 0; h < s[2]; ++h)
                for (std::size_t w = 0; w < s[3]; ++w) {
                    Shape i{n, c, h, w};
                    total += static_cast<double>(get(y->view(), i)) * get(dy, i);
                }
    return total;
}

void finite_difference_test() {
    auto x = make_tensor({2, 4, 2, 3});
    auto dy = make_tensor({2, 4, 2, 3});
    auto scale = make_tensor({4});
    auto bias = make_tensor({4});
    const float scales[] = {1.2f, -0.7f, 0.0f, 2.1f};
    for (std::size_t c = 0; c < 4; ++c) {
        put(scale, {c}, scales[c]);
        put(bias, {c}, static_cast<float>(c) * 0.2f);
    }
    for (std::size_t n = 0; n < 2; ++n)
        for (std::size_t c = 0; c < 4; ++c)
            for (std::size_t h = 0; h < 2; ++h)
                for (std::size_t w = 0; w < 3; ++w) {
                    const int k = static_cast<int>(((n * 4 + c) * 2 + h) * 3 + w);
                    put(x, {n, c, h, w}, static_cast<float>((k * 7) % 19 - 9) * 0.3f);
                    put(dy, {n, c, h, w}, static_cast<float>((k * 5) % 13 - 6) * 0.2f);
                }
    constexpr float epsilon = 0.07f;
    constexpr float step = 0.002f;
    for (std::size_t groups : {std::size_t{1}, std::size_t{2}, std::size_t{4}}) {
        auto result = group_norm_backward(x.view(), dy.view(), groups, scale.view(), bias.view(), epsilon);
        assert(result);
        assert(result->input_gradient.shape() == x.shape());
        assert(result->scale_gradient.shape() == scale.shape());
        assert(result->bias_gradient.shape() == bias.shape());
        for (std::size_t n = 0; n < 2; ++n)
            for (std::size_t c = 0; c < 4; ++c)
                for (std::size_t h = 0; h < 2; ++h)
                    for (std::size_t w = 0; w < 3; ++w) {
                        Shape i{n, c, h, w};
                        float original = get(x.view(), i);
                        put(x, i, original + step);
                        double plus = loss(x.view(), dy.view(), groups, scale.view(), bias.view(), epsilon);
                        put(x, i, original - step);
                        double minus = loss(x.view(), dy.view(), groups, scale.view(), bias.view(), epsilon);
                        put(x, i, original);
                        near(get(result->input_gradient.view(), i), (plus - minus) / (2 * step), 0.0015);
                    }
        for (std::size_t c = 0; c < 4; ++c) {
            for (int parameter = 0; parameter < 2; ++parameter) {
                Tensor& p = parameter == 0 ? scale : bias;
                float original = get(p.view(), {c});
                put(p, {c}, original + step);
                double plus = loss(x.view(), dy.view(), groups, scale.view(), bias.view(), epsilon);
                put(p, {c}, original - step);
                double minus = loss(x.view(), dy.view(), groups, scale.view(), bias.view(), epsilon);
                put(p, {c}, original);
                TensorView gradient = parameter == 0 ? result->scale_gradient.view() : result->bias_gradient.view();
                near(get(gradient, {c}), (plus - minus) / (2 * step), 0.0015);
            }
        }
    }
}

void strided_test() {
    auto backing = make_tensor({1, 2, 2, 3});
    auto upstream = make_tensor({1, 2, 2, 3});
    auto scale = make_tensor({2});
    auto bias = make_tensor({2});
    for (std::size_t c = 0; c < 2; ++c) {
        put(scale, {c}, 1.0f + static_cast<float>(c));
        put(bias, {c}, 0.0f);
        for (std::size_t h = 0; h < 2; ++h)
            for (std::size_t w = 0; w < 3; ++w) {
                put(backing, {0, c, h, w}, static_cast<float>(c * 6 + h * 3 + w));
                put(upstream, {0, c, h, w}, static_cast<float>(w) - 0.5f);
            }
    }
    // Transpose the two spatial axes using the existing layout strides.
    auto x = backing.view();
    auto dy = upstream.view();
    std::swap(x.layout.shape[2], x.layout.shape[3]);
    std::swap(x.layout.strides[2], x.layout.strides[3]);
    std::swap(dy.layout.shape[2], dy.layout.shape[3]);
    std::swap(dy.layout.strides[2], dy.layout.strides[3]);
    auto packed_x = pack(x);
    auto packed_dy = pack(dy);
    assert(packed_x && packed_dy);
    auto a = group_norm_backward(x, dy, 1, scale.view(), bias.view(), 0.01f);
    auto b = group_norm_backward(packed_x->view(), packed_dy->view(), 1, scale.view(), bias.view(), 0.01f);
    assert(a && b);
    for (std::size_t c = 0; c < 2; ++c) {
        near(get(a->scale_gradient.view(), {c}), get(b->scale_gradient.view(), {c}));
        near(get(a->bias_gradient.view(), {c}), get(b->bias_gradient.view(), {c}));
        for (std::size_t h = 0; h < 3; ++h)
            for (std::size_t w = 0; w < 2; ++w)
                near(get(a->input_gradient.view(), {0, c, h, w}), get(b->input_gradient.view(), {0, c, h, w}));
    }
}

void edge_test() {
    auto x = make_tensor({1, 2, 1, 1});
    auto dy = make_tensor({1, 2, 1, 1});
    auto scale = make_tensor({2});
    auto bias = make_tensor({2});
    for (std::size_t c = 0; c < 2; ++c) {
        put(x, {0, c, 0, 0}, 3.0f);
        put(dy, {0, c, 0, 0}, static_cast<float>(c + 1));
        put(scale, {c}, 2.0f);
        put(bias, {c}, 1.0f);
    }
    auto r = group_norm_backward(x.view(), dy.view(), 2, scale.view(), bias.view(), 0.1f);
    assert(r);
    for (std::size_t c = 0; c < 2; ++c) {
        near(get(r->input_gradient.view(), {0, c, 0, 0}), 0);
        near(get(r->scale_gradient.view(), {c}), 0);
        near(get(r->bias_gradient.view(), {c}), static_cast<double>(c + 1));
    }
    assert(!group_norm_backward(x.view(), dy.view(), 2, scale.view(), bias.view(), 0));
    assert(!group_norm_backward(x.view(), dy.view(), 0, scale.view(), bias.view(), 0.1f));
    assert(!group_norm_backward(x.view(), dy.view(), 3, scale.view(), bias.view(), 0.1f));
    assert(!group_norm_backward(x.view(), dy.view(), 1, scale.view(), bias.view(), -1));
    assert(!group_norm_backward(x.view(), dy.view(), 1, scale.view(), bias.view(), std::numeric_limits<float>::quiet_NaN()));
    assert(!group_norm_backward(x.view(), scale.view(), 1, scale.view(), bias.view(), 0.1f));
    assert(!group_norm_backward(x.view(), dy.view(), 1, x.view(), bias.view(), 0.1f));
    std::stop_source source;
    source.request_stop();
    assert(!group_norm_backward(x.view(), dy.view(), 1, scale.view(), bias.view(), 0.1f, source.get_token()));
    put(dy, {0, 0, 0, 0}, std::numeric_limits<float>::infinity());
    assert(!group_norm_backward(x.view(), dy.view(), 1, scale.view(), bias.view(), 0.1f));
    put(dy, {0, 0, 0, 0}, 1);
    put(bias, {0}, std::numeric_limits<float>::quiet_NaN());
    assert(!group_norm_backward(x.view(), dy.view(), 1, scale.view(), bias.view(), 0.1f));
    put(bias, {0}, 0);
    put(x, {0, 0, 0, 0}, std::numeric_limits<float>::infinity());
    assert(!group_norm_backward(x.view(), dy.view(), 1, scale.view(), bias.view(), 0.1f));
    auto empty = make_tensor({0, 2, 3, 4});
    auto e = group_norm_backward(empty.view(), empty.view(), 1, scale.view(), bias.view(), 0);
    assert(e);
    assert(e->input_gradient.shape() == empty.shape());
    for (std::size_t c = 0; c < 2; ++c) {
        near(get(e->scale_gradient.view(), {c}), 0);
        near(get(e->bias_gradient.view(), {c}), 0);
    }
    put(scale, {0}, std::numeric_limits<float>::infinity());
    assert(!group_norm_backward(empty.view(), empty.view(), 1, scale.view(), bias.view(), 0));
}


void test_extreme_weighted_group_gradients() {
    const float hi=std::numeric_limits<float>::max();
    auto x=make_tensor({1,1,1,3}),dy=make_tensor({1,1,1,3});
    auto scale=make_tensor({1}),bias=make_tensor({1});
    put(scale,{0},1);put(bias,{0},0);
    put(dy,{0,0,0,0},hi);put(dy,{0,0,0,1},1);put(dy,{0,0,0,2},-hi);
    auto residual=group_norm_backward(x.view(),dy.view(),1,scale.view(),bias.view(),1);
    assert(residual);
    near(get(residual->input_gradient.view(),{0,0,0,1}),2.0/3);
    near(get(residual->bias_gradient.view(),{0}),1);
    // Actual group forward/backward across three batch items with a strided
    // width-two seed. xhat on the last pixel is +1 for each item, so both
    // shared scale and bias gradients retain the unit residual.
    auto input=make_tensor({3,1,1,2}),seed_backing=make_tensor({3,1,1,4});
    const float weights[]{hi,1,-hi};
    for(std::size_t n=0;n<3;++n) {
        put(input,{n,0,0,0},-1);put(input,{n,0,0,1},1);
        put(seed_backing,{n,0,0,2},weights[n]);
        put(seed_backing,{n,0,0,1},99);put(seed_backing,{n,0,0,3},99);
    }
    TensorView seed=seed_backing.view();seed.layout.shape[3]=2;seed.layout.strides[3]*=2;
    auto forward=group_norm(input.view(),1,scale.view(),bias.view(),0);
    assert(forward);near(get(forward->view(),{0,0,0,1}),1);
    auto actual=group_norm_backward(input.view(),seed,1,scale.view(),bias.view(),0);
    assert(actual);
    near(get(actual->scale_gradient.view(),{0}),1);
    near(get(actual->bias_gradient.view(),{0}),1);
    assert(actual->input_gradient.view().storage.data()!=seed.storage.data());
    put(seed_backing,{1,0,0,2},99);
    near(get(actual->scale_gradient.view(),{0}),1);
    near(get(actual->bias_gradient.view(),{0}),1);
    std::puts("instrumentation: actual strided GroupNorm forward/backward retains shared affine gradient residuals and independent owner");
}
void test_group_mean_residual() {
    auto backing=make_tensor({1,1,1,6}),seed=make_tensor({1,1,1,3});
    put(backing,{0,0,0,0},1e19f);put(backing,{0,0,0,2},1);put(backing,{0,0,0,4},-1e19f);
    put(seed,{0,0,0,1},1);
    TensorView strided=backing.view();strided.layout.shape[3]=3;strided.layout.strides[3]*=2;
    auto scale=make_tensor({1}),bias=make_tensor({1});put(scale,{0},1e19f);
    auto f=group_norm(strided,1,scale.view(),bias.view(),0);
    auto b=group_norm_backward(strided,seed.view(),1,scale.view(),bias.view(),0);
    assert(f&&b);
    const double expected=std::sqrt(2./3);
    assert(std::abs(get(f->view(),{0,0,0,1})/expected-1)<1e-6);
    assert(std::abs(get(b->scale_gradient.view(),{0})/(expected/static_cast<double>(1e19f))-1)<1e-6);
    assert(get(b->bias_gradient.view(),{0})==1);
    put(backing,{0,0,0,2},99);
    assert(std::abs(get(f->view(),{0,0,0,1})/expected-1)<1e-6);
    assert(std::abs(get(b->scale_gradient.view(),{0})/(expected/static_cast<double>(1e19f))-1)<1e-6);
    std::puts("instrumentation: actual strided GroupNorm forward and scale VJP preserve finite mean residual and independent owners");
}
} // namespace

int main() {
    finite_difference_test();
    strided_test();
    edge_test();
    test_extreme_weighted_group_gradients();
    test_group_mean_residual();
}
