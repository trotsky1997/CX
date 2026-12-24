// SPDX-License-Identifier: Apache-2.0
#include "cx/tensor/scatter_reduce_backward.hpp"
#include <cassert>
#include <cmath>
#include <initializer_list>

using namespace cx::tensor;

namespace {
Tensor make_tensor(Shape shape, std::initializer_list<float> values) {
    auto t = Tensor::zeros(DType::f32, shape);
    assert(t);
    auto view = t->view();
    std::size_t i = 0;
    for (float v : values) {
        auto w = write_f32(view, index_from_linear(shape, i++), v);
        assert(w);
    }
    return std::move(*t);
}
void expect(TensorView t, const Shape& shape, std::initializer_list<float> values) {
    assert(t.shape() == shape);
    std::size_t i = 0;
    for (float expected : values) {
        auto v = read_f32(t, index_from_linear(shape, i++));
        assert(v && std::fabs(*v - expected) < 1e-5f);
    }
}
void axis_examples() {
    auto base = make_tensor({2, 3}, {1, 2, 3, 4, 5, 6});
    auto updates = make_tensor({2, 3}, {7, 8, 9, 10, 11, 12});
    auto grad = make_tensor({2, 3}, {2, 4, 6, 8, 10, 12});
    Indices indices{{3}, {1, 1, 0}};
    auto sum = scatter_reduce_backward(base.view(), 1, indices, updates.view(),
                                       grad.view(), ScatterBackwardOp::sum);
    assert(sum && sum->base && sum->updates);
    expect(sum->base->view(), {2, 3}, {2, 4, 6, 8, 10, 12});
    expect(sum->updates->view(), {2, 3}, {4, 4, 2, 10, 10, 8});
    auto mean = scatter_reduce_backward(base.view(), 1, indices, updates.view(),
                                        grad.view(), ScatterBackwardOp::mean);
    assert(mean && mean->base && mean->updates);
    expect(mean->base->view(), {2, 3}, {1, 4.0f/3, 6, 4, 10.0f/3, 12});
    expect(mean->updates->view(), {2, 3}, {4.0f/3, 4.0f/3, 1, 10.0f/3, 10.0f/3, 4});
    auto excluded = scatter_reduce_backward(base.view(), 1, indices, updates.view(),
        grad.view(), ScatterBackwardOp::mean, false, true, true);
    assert(excluded && excluded->base && excluded->updates);
    expect(excluded->base->view(), {2, 3}, {0, 0, 0, 0, 0, 0});
    expect(excluded->updates->view(), {2, 3}, {2, 2, 2, 5, 5, 8});
    expect(base.view(), {2, 3}, {1, 2, 3, 4, 5, 6});
}
void full_examples() {
    auto base = make_tensor({2, 2}, {0, 0, 0, 0});
    auto updates = make_tensor({3}, {1, 2, 3});
    auto grad = make_tensor({2, 2}, {3, 6, 9, 12});
    Indices indices{{3}, {2, 2, 0}};
    auto r = scatter_reduce_backward(base.view(), indices, updates.view(), grad.view(),
                                     ScatterBackwardOp::mean, false, false, true);
    assert(r && !r->base && r->updates);
    expect(r->updates->view(), {3}, {4.5f, 4.5f, 3});
    auto s = scatter_reduce_backward(base.view(), indices, updates.view(), grad.view(),
                                     ScatterBackwardOp::sum, false, true, false);
    assert(s && s->base && !s->updates);
    expect(s->base->view(), {2, 2}, {0, 0, 0, 0});
    Indices bad{{3}, {2, -1, 0}};
    assert(!scatter_reduce_backward(base.view(), bad, updates.view(), grad.view(), ScatterBackwardOp::sum));
    bad.values[1] = 4;
    assert(!scatter_reduce_backward(base.view(), bad, updates.view(), grad.view(), ScatterBackwardOp::sum));
    assert(!scatter_reduce_backward(base.view(), indices, updates.view(), grad.view(), ScatterBackwardOp::minimum));
    assert(!scatter_reduce_backward(base.view(), indices, updates.view(), grad.view(), ScatterBackwardOp::maximum));
    assert(!scatter_reduce_backward(base.view(), 2, indices, updates.view(), grad.view(), ScatterBackwardOp::sum));
    auto wrong_grad = make_tensor({4}, {1, 2, 3, 4});
    assert(!scatter_reduce_backward(base.view(), indices, updates.view(), wrong_grad.view(), ScatterBackwardOp::sum));
    Indices malformed{{3}, {0}};
    assert(!scatter_reduce_backward(base.view(), malformed, updates.view(), grad.view(), ScatterBackwardOp::sum));
}
} // namespace

int main() {
    axis_examples();
    full_examples();
}
