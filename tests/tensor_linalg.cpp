// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/linalg.hpp>
#include <cx/tensor/matmul.hpp>

#include <cassert>
#include <cmath>
#include <limits>
#include <cstdio>

using namespace cx::tensor;

static Tensor make(Shape shape, std::initializer_list<float> values) {
    auto t = Tensor::allocate(DType::f32, std::move(shape));
    assert(t);
    auto v = t->view();
    std::size_t i = 0;
    for (float x : values) assert(write_f32(v, index_from_linear(t->shape(), i++), x));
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
    near(*read_f32(x->view(), Shape{0}), 3.0f);
    near(*read_f32(x->view(), Shape{1}), std::sqrt(2.0f));

    auto matrix_rhs = make({2,2}, {6,2,5,4});
    auto xm = triangular_solve(l->view(), matrix_rhs.view());
    assert(xm);
    near(*read_f32(xm->view(), Shape{0,0}), 3.0f);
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

    // Exact residual survives large finite cancellation in triangular substitution.
    const float large = std::numeric_limits<float>::max();
    auto lower = make({4,4}, {1,0,0,0, 0,1,0,0, 0,0,1,0, large,1,-large,1});
    auto target = make({4,1}, {1,1,1,2});
    auto solved = triangular_solve(lower.view(), target.view(), Triangle::lower, false, 16);
    assert(solved && solved->shape() == Shape({4,1}));
    for (std::size_t i=0; i<4; ++i)
        assert(*read_f32(solved->view(), Shape{i,0}) == 1.0f);
    // Real operational probe: multiply the actual returned owning solution.
    auto residual = matmul(lower.view(), solved->view());
    assert(residual);
    for (std::size_t i=0; i<4; ++i)
        assert(*read_f32(residual->view(), Shape{i,0}) == *read_f32(target.view(), Shape{i,0}));
    auto trans = transpose(lower.layout(), Shape{1,0});
    assert(trans);
    TensorView upper{*trans, lower.view().storage};
    auto reverse = triangular_solve(upper, target.view(), Triangle::upper, true);
    assert(reverse && *read_f32(reverse->view(), Shape{3,0}) == 1.0f);
    auto insufficient = triangular_solve(lower.view(), target.view(), Triangle::lower, false, 15);
    assert(!insufficient);
    assert(write_f32(target.view(), Shape{3,0}, 42.0f));
    assert(*read_f32(solved->view(), Shape{3,0}) == 1.0f);

    // SPD determinant is positive in exact arithmetic on these stored F32
    // numbers; rounding sqrt(a00) to F32 before the next pivot rejects it.
    const float above=std::nextafter(1.f,2.f),below=std::nextafter(1.f,0.f);
    auto near_spd=make({2,2},{above,1,1,below});
    assert(static_cast<double>(above)*below>1.0);
    auto accurate=cholesky(near_spd.view(),Triangle::lower,16);
    assert(accurate);
    auto actual_pivot=read_f32(accurate->view(),Shape{1,1});
    const double reference=std::sqrt(static_cast<double>(below)-1.0/static_cast<double>(above));
    assert(actual_pivot&&std::abs(*actual_pivot-reference)<1e-9);
    assert(!cholesky(near_spd.view(),Triangle::lower,15));
    auto near_indefinite=make({2,2},{1,1,1,below});
    assert(!cholesky(near_indefinite.view()));
    // Actual strided input -> upper/lower Cholesky -> triangular solve and
    // matmul, with separate returned buffers and stable data after mutation.
    auto layout_near=transpose(near_spd.layout(),Shape{1,0});assert(layout_near);
    auto upper_near=cholesky({*layout_near,near_spd.view().storage},Triangle::upper,16);
    assert(upper_near&&*read_f32(upper_near->view(),Shape{0,1})==*read_f32(accurate->view(),Shape{1,0}));
    auto rhs_near=make({2,1},{0,*actual_pivot});
    auto near_solution=triangular_solve(upper_near->view(),rhs_near.view(),Triangle::upper,true,8);
    assert(near_solution&&*read_f32(near_solution->view(),Shape{0,0})==0&&*read_f32(near_solution->view(),Shape{1,0})==1);
    auto exact_rhs=matmul(accurate->view(),near_solution->view());
    assert(exact_rhs&&*read_f32(exact_rhs->view(),Shape{0,0})==0&&*read_f32(exact_rhs->view(),Shape{1,0})==*actual_pivot);
    assert(accurate->view().storage.data()!=near_spd.view().storage.data());
    assert(write_f32(near_spd.view(),Shape{1,1},0));
    assert(*read_f32(accurate->view(),Shape{1,1})==*actual_pivot);
    std::puts("instrumentation: actual strided near-SPD upper/lower Cholesky and solve/matmul retain positive pivot and owning output");
}
