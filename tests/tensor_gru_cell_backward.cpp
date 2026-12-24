// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/gru_cell_backward.hpp>

#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <source_location>
#include <initializer_list>

using namespace cx::tensor;

namespace {
void require(bool condition,std::source_location location=std::source_location::current()) {
    if(!condition){std::fprintf(stderr,"%s:%u\n",location.file_name(),location.line());std::abort();}
}

Tensor make(Shape shape, std::initializer_list<float> values) {
    auto t = Tensor::zeros(DType::f32, shape);
    require(t.has_value());
    auto it = values.begin();
    std::size_t count = 1;
    for (auto d : shape) count *= d;
    require(count == values.size());
    for (std::size_t i = 0; i < count; ++i) {
        auto ix = index_from_linear(shape, i);
        require(write_f32(t->view(), ix, *it++).has_value());
    }
    return std::move(*t);
}

void near(TensorView t, std::size_t linear, float expected) {
    auto ix = index_from_linear(t.shape(), linear);
    auto v = read_f32(t, ix);
    require(v.has_value());
    require(std::abs(*v - expected) < 2e-5f);
}

void zero_weights_batch() {
    auto x = make({2, 2}, {1, 2, 3, 4});
    auto h = make({2, 2}, {2, -2, 4, 6});
    auto g = make({2, 2}, {1, 2, -1, 3});
    auto wi = make({6, 2}, {0,0, 0,0, 0,0, 0,0, 0,0, 0,0});
    auto wh = make({6, 2}, {0,0, 0,0, 0,0, 0,0, 0,0, 0,0});
    auto bi = make({6}, {0,0,0,0,0,0});
    auto bh = make({6}, {0,0,0,0,0,0});
    auto d = gru_cell_backward(x.view(), h.view(),
        GruWeights{wi.view(), wh.view(), bi.view(), bh.view()}, g.view());
    require(d.has_value());
    near(d->previous_hidden.view(), 0, 0.5f);
    near(d->previous_hidden.view(), 1, 1.0f);
    near(d->previous_hidden.view(), 2, -0.5f);
    near(d->previous_hidden.view(), 3, 1.5f);
    for (std::size_t i = 0; i < 4; ++i) near(d->input.view(), i, 0);
    // Gate derivatives for the two examples sum to [ -0.5, 3.5, 0, 0, 0, 2.5 ].
    const float gates[] = {-0.5f, 3.5f, 0, 0, 0, 2.5f};
    require(d->input_bias.has_value() && d->recurrent_bias.has_value());
    for (std::size_t i = 0; i < 6; ++i) {
        near(d->input_bias->view(), i, gates[i]);
        near(d->recurrent_bias->view(), i, gates[i]);
    }
    near(d->input_weights.view(), 0, -2.5f);
    near(d->input_weights.view(), 1, -3.0f);
    near(d->input_weights.view(), 10, 5.5f);
    near(d->input_weights.view(), 11, 8.0f);
    near(d->recurrent_weights.view(), 0, -3.0f);
    near(d->recurrent_weights.view(), 1, -7.0f);
    near(d->recurrent_weights.view(), 10, 4.0f);
    near(d->recurrent_weights.view(), 11, 3.5f);
}

void scalar_candidate() {
    auto x = make({1, 1}, {2});
    auto h = make({1, 1}, {1});
    auto g = make({1, 1}, {1});
    auto wi = make({3, 1}, {0, 0, 0});
    auto wh = make({3, 1}, {0, 0, 2});
    auto b = make({3}, {0, 0, 0});
    auto d = gru_cell_backward(x.view(), h.view(),
        GruWeights{wi.view(), wh.view(), b.view(), {}}, g.view());
    require(d.has_value());
    require(d->input_bias.has_value() && !d->recurrent_bias);
    const float n = std::tanh(1.0f);
    const float dn = 0.5f * (1 - n * n);
    const float dz = (1 - n) * 0.25f;
    const float dr = dn * 2 * 0.25f;
    near(d->input_bias->view(), 0, dz);
    near(d->input_bias->view(), 1, dr);
    near(d->input_bias->view(), 2, dn);
    near(d->previous_hidden.view(), 0, 0.5f + dn);
    near(d->input.view(), 0, 0);
    near(d->input_weights.view(), 0, 2 * dz);
    near(d->input_weights.view(), 1, 2 * dr);
    near(d->input_weights.view(), 2, 2 * dn);
    near(d->recurrent_weights.view(), 0, dz);
    near(d->recurrent_weights.view(), 1, dr);
    near(d->recurrent_weights.view(), 2, 0.5f * dn);
}

void reset_before_matrix() {
    auto x = make({1, 1}, {0});
    auto h = make({1, 2}, {1, 2});
    auto g = make({1, 2}, {1, 0});
    auto wi = make({6, 1}, {0,0,0,0,0,0});
    auto wh = make({6, 2}, {0,0, 0,0, 0,0, 0,0, 0,2, 0,0});
    auto bi = make({6}, {0,0,0,1,0,0});
    auto d = gru_cell_backward(x.view(), h.view(),
        GruWeights{wi.view(), wh.view(), bi.view(), {}}, g.view());
    require(d.has_value());
    const float r = 1 / (1 + std::exp(-1.0f));
    const float n = std::tanh(4 * r);
    const float dn = 0.5f * (1 - n * n);
    near(d->previous_hidden.view(), 0, 0.5f);
    near(d->previous_hidden.view(), 1, 2 * r * dn);
    near(d->input_bias->view(), 3, 4 * dn * r * (1 - r));
    near(d->recurrent_weights.view(), 9, 2 * r * dn);
}

void shapes_and_zero() {
    auto x = make({1, 1}, {0});
    auto h = make({1, 1}, {0});
    auto g = make({1, 1}, {0});
    auto wi = make({3, 1}, {0,0,0});
    auto wh = make({3, 1}, {0,0,0});
    auto bad = make({1, 2}, {0,0});
    GruWeights w{wi.view(), wh.view(), {}, {}};
    auto d = gru_cell_backward(x.view(), h.view(), w, g.view());
    require(d.has_value());
    near(d->input.view(), 0, 0);
    near(d->previous_hidden.view(), 0, 0);
    for (std::size_t i = 0; i < 3; ++i) {
        near(d->input_weights.view(), i, 0);
        near(d->recurrent_weights.view(), i, 0);
    }
    require(!gru_cell_backward(x.view(), h.view(), w, bad.view()).has_value());
    require(!gru_cell_backward(bad.view(), h.view(), w, g.view()).has_value());
    w.input_bias = x.view();
    require(!gru_cell_backward(x.view(), h.view(), w, g.view()).has_value());
    w.input_bias.reset();
    require(!gru_cell_backward(x.view(), h.view(), w, g.view(), 1).has_value());
}
} // namespace

int main() {
    zero_weights_batch();
    scalar_candidate();
    reset_before_matrix();
    shapes_and_zero();
}
