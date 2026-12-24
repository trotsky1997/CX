// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/linalg.hpp>

#include <cassert>
#include <cmath>
#include <limits>

using namespace cx::tensor;

static Tensor make(Shape shape, std::initializer_list<float> values) {
    auto t = Tensor::allocate(DType::f32, std::move(shape));
    assert(t);
    auto v = t->view();
    std::size_t i = 0;
    for (float x : values) assert(detail::linear(v, i++, x));
    return std::move(*t);
}
static void near(float a, float b) { assert(std::abs(a-b) < 1e-4f); }

int main() {
    auto a = make({2,2}, {4,2,2,3});
    auto l = cholesky(a.view());
    assert(l);
    near(*read_f32(l->view(), Shape{0,0}), 2);
    near(*read_f32(l->view(), Shape{1,0}), 1);
    near(*read_f32(l->view(), Shape{1,1}), std::sqrt(2.0f));
    auto u = cholesky(a.view(), Triangle::upper);
    assert(u);
    near(*read_f32(u->view(), Shape{0,1}), 1);

    auto rhs = make({2}, {6,5});
    auto x = triangular_solve(l->view(), rhs.view());
    assert(x);
    near(*read_f32(x->view(), Shape{0}), 1.5f);
    near(*read_f32(x->view(), Shape{1}), 2.0f);

    auto matrix_rhs = make({2,2}, {6,2,5,4});
    auto xm = triangular_solve(l->view(), matrix_rhs.view());
    assert(xm);
    near(*read_f32(xm->view(), Shape{0,0}), 1.5f);
    auto xt = triangular_solve(l->view(), rhs.view(), Triangle::lower, true);
    assert(xt);

    auto transposed_layout = transpose(a.layout(), Shape{1,0});
    assert(transposed_layout);
    TensorView transposed{*transposed_layout, a.view().storage};
    assert(cholesky(transposed));

    auto nonsquare = make({2,3}, {1,2,3,4,5,6});
    assert(!cholesky(nonsquare.view()));
    auto indefinite = make({2,2}, {1,2,2,1});
    assert(!cholesky(indefinite.view()));
    auto zero_diag = make({2,2}, {1,0,0,0});
    assert(!triangular_solve(zero_diag.view(), rhs.view()));
    auto bad = make({1,1}, {std::numeric_limits<float>::infinity()});
    assert(!cholesky(bad.view()));
}
