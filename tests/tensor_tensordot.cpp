// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/tensordot.hpp>
#include <array>
#include <cassert>
#include <cstddef>
#include <utility>
#include <cmath>
#include <cstdio>
#include <limits>

using namespace cx::tensor;

namespace {
Tensor make_tensor(Shape shape) {
    auto result = Tensor::allocate(DType::f32, shape);
    assert(result);
    auto count = elements(shape);
    assert(count);
    for (std::size_t i = 0; i < *count; ++i) {
        auto status = write_f32(result->view(), index_from_linear(shape, i),
                                static_cast<float>(i + 1));
        assert(status);
    }
    return std::move(*result);
}

float at(TensorView view, Shape index) {
    auto value = read_f32(view, index);
    assert(value);
    return *value;
}

void test_matrix() {
    auto a = make_tensor({2, 3});
    auto b = make_tensor({3, 2});
    const std::array<std::size_t, 1> x{1}, y{0};
    auto result = tensordot(a.view(), b.view(), x, y);
    assert(result);
    assert((result->shape() == Shape{2, 2}));
    assert(at(result->view(), {0, 0}) == 22.0f);
    assert(at(result->view(), {0, 1}) == 28.0f);
    assert(at(result->view(), {1, 0}) == 49.0f);
    assert(at(result->view(), {1, 1}) == 64.0f);
    auto limited = tensordot(a.view(), b.view(), x, y, sizeof(float));
    assert(!limited);
}

void test_multiple_axes() {
    auto a = make_tensor({2, 3, 4});
    auto b = make_tensor({4, 5, 3, 2});
    const std::array<std::size_t, 2> x{2, 1}, y{0, 2};
    auto result = tensordot(a.view(), b.view(), x, y);
    assert(result);
    assert((result->shape() == Shape{2, 5, 2}));
    for (std::size_t i = 0; i < 2; ++i)
        for (std::size_t j = 0; j < 5; ++j)
            for (std::size_t l = 0; l < 2; ++l) {
                float expected = 0;
                for (std::size_t p = 0; p < 4; ++p)
                    for (std::size_t q = 0; q < 3; ++q)
                        expected += at(a.view(), {i, q, p}) * at(b.view(), {p, j, q, l});
                assert(at(result->view(), {i, j, l}) == expected);
            }
}

void test_scalar_and_outer() {
    auto scalar = make_tensor({});
    auto vector = make_tensor({3});
    auto scaled = tensordot(scalar.view(), vector.view(), {}, {});
    assert(scaled);
    assert((scaled->shape() == Shape{3}));
    assert(at(scaled->view(), {2}) == 3.0f);
    auto outer = tensordot(vector.view(), vector.view(), {}, {});
    assert(outer);
    assert((outer->shape() == Shape{3, 3}));
    assert(at(outer->view(), {1, 2}) == 6.0f);
    const std::array<std::size_t, 1> axis{0};
    auto dot = tensordot(vector.view(), vector.view(), axis, axis);
    assert(dot);
    assert(dot->shape().empty());
    assert(at(dot->view(), {}) == 14.0f);
    auto product = tensordot(scalar.view(), scalar.view(), {}, {});
    assert(product);
    assert(product->shape().empty());
    assert(at(product->view(), {}) == 1.0f);
}

void test_zero_extents() {
    auto a = make_tensor({2, 0});
    auto b = make_tensor({0, 3});
    const std::array<std::size_t, 1> x{1}, y{0};
    auto result = tensordot(a.view(), b.view(), x, y);
    assert(result);
    assert((result->shape() == Shape{2, 3}));
    for (std::size_t i = 0; i < 2; ++i)
        for (std::size_t j = 0; j < 3; ++j)
            assert(at(result->view(), {i, j}) == 0.0f);
    auto empty = tensordot(a.view(), b.view(), {}, {});
    assert(empty);
    assert((empty->shape() == Shape{2, 0, 0, 3}));
}

void test_strided() {
    auto a = make_tensor({2, 3});
    auto b = make_tensor({2});
    const std::array<std::size_t, 2> permutation{1, 0};
    auto layout = transpose(a.layout(), permutation);
    assert(layout);
    TensorView transposed{*layout, a.view().storage};
    const std::array<std::size_t, 1> lhs_axis{1}, rhs_axis{0};
    auto wrong_axis = tensordot(transposed, b.view(), rhs_axis, rhs_axis);
    assert(!wrong_axis && wrong_axis.error().code == ErrorCode::incompatible_shape);
    auto result = tensordot(transposed, b.view(), lhs_axis, rhs_axis);
    assert(result);
    assert((result->shape() == Shape{3}));
    assert(at(result->view(), {0}) == 9.0f);
    assert(at(result->view(), {1}) == 12.0f);
    assert(at(result->view(), {2}) == 15.0f);
}

void test_errors() {
    auto a = make_tensor({2, 2});
    const std::array<std::size_t, 2> repeated{0, 0}, distinct{0, 1};
    const std::array<std::size_t, 1> invalid{2}, valid{0};
    auto repeat = tensordot(a.view(), a.view(), repeated, distinct);
    assert(!repeat && repeat.error().code == ErrorCode::invalid_axis);
    auto repeat_b = tensordot(a.view(), a.view(), distinct, repeated);
    assert(!repeat_b && repeat_b.error().code == ErrorCode::invalid_axis);
    auto range = tensordot(a.view(), a.view(), invalid, valid);
    assert(!range && range.error().code == ErrorCode::invalid_axis);
    auto length = tensordot(a.view(), a.view(), distinct, valid);
    assert(!length && length.error().code == ErrorCode::invalid_axis);
    auto b = make_tensor({3});
    auto mismatch = tensordot(a.view(), b.view(), valid, valid);
    assert(!mismatch && mismatch.error().code == ErrorCode::incompatible_shape);
    auto bad = a.view();
    bad.layout.dtype = DType::i32;
    auto dtype = tensordot(bad, a.view(), {}, {});
    assert(!dtype && dtype.error().code == ErrorCode::dtype);
    bad = a.view();
    bad.layout.offset = bad.storage.size();
    auto bounds = tensordot(bad, a.view(), {}, {});
    assert(!bounds && bounds.error().code == ErrorCode::bounds);
    auto high = make_tensor(Shape(max_rank, 1));
    auto rank = tensordot(high.view(), b.view(), {}, {});
    assert(!rank && rank.error().code == ErrorCode::invalid_shape);
}

void test_contraction_residual_and_instrumentation() {
    const float hi=std::numeric_limits<float>::max(),inf=std::numeric_limits<float>::infinity();
    auto vector=[](Shape shape,std::initializer_list<float> values) {
        auto result=Tensor::allocate(DType::f32,shape);assert(result);
        std::size_t i=0;for(float x:values)assert(write_f32(result->view(),index_from_linear(shape,i++),x));
        return std::move(*result);
    };
    const std::array<std::size_t,1> axis{0};
    auto a=vector({3},{hi,1,-hi}),b=vector({3},{2,1,2});
    auto scalar=tensordot(a.view(),b.view(),axis,axis);
    assert(scalar&&at(scalar->view(),{})==1);
    auto nonfinite=vector({3},{inf,1,-inf});
    auto nan=tensordot(nonfinite.view(),b.view(),axis,axis);
    assert(nan&&std::isnan(at(nan->view(),{})));
    // Real transposed two-axis contraction then another contraction.
    auto backing=vector({2,2},{hi,-hi,1,0});
    const std::array<std::size_t,2> axes{0,1}, perm{1,0};
    auto strides=transpose(backing.layout(),perm);assert(strides);
    auto right=vector({2,2,2},{2,2,1,2,2,2,1,1});
    auto result=tensordot({*strides,backing.view().storage},right.view(),axes,axes,8);
    assert(result&&result->shape()==Shape({2}));
    assert(at(result->view(),{0})==1&&at(result->view(),{1})==2);
    auto short_budget=tensordot({*strides,backing.view().storage},right.view(),axes,axes,7);
    assert(!short_budget&&short_budget.error().code==ErrorCode::allocation);
    auto weights=vector({2},{3,4});
    auto total=tensordot(result->view(),weights.view(),axis,axis);
    assert(total&&at(total->view(),{})==11);
    assert(result->view().storage.data()!=backing.view().storage.data());
    assert(total->view().storage.data()!=result->view().storage.data());
    assert(write_f32(backing.view(),Shape{1,0},99));
    assert(write_f32(result->view(),Shape{0},99));
    assert(at(total->view(),{})==11);
    std::puts("instrumentation: actual strided two-axis tensordot and chained contraction retain finite residual, exact budget and ownership");
}
} // namespace

int main() {
    test_matrix();
    test_multiple_axes();
    test_scalar_and_outer();
    test_zero_extents();
    test_strided();
    test_errors();
    test_contraction_residual_and_instrumentation();
}
