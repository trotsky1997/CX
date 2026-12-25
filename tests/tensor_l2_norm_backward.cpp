// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/l2_norm_backward.hpp>

#include <cassert>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

namespace {

using cx::tensor::DType;
using cx::tensor::ErrorCode;
using cx::tensor::Shape;
using cx::tensor::Tensor;
using cx::tensor::TensorView;
using cx::tensor::elements;
using cx::tensor::index_from_linear;
using cx::tensor::l2_norm;
using cx::tensor::l2_norm_backward;
using cx::tensor::read_f32;
using cx::tensor::write_f32;

Tensor make_f32_tensor(const Shape& shape, const std::vector<float>& values) {
    auto count = elements(shape);
    assert(count.has_value());
    assert(*count == values.size());
    auto tensor = Tensor::allocate(DType::f32, shape);
    assert(tensor.has_value());
    auto dest = tensor->view();
    for (std::size_t i = 0; i < values.size(); ++i) {
        auto status = write_f32(dest, index_from_linear(shape, i), values[i]);
        assert(status.has_value());
    }
    return std::move(*tensor);
}

void expect_close(float actual, float expected, float tolerance = 1e-5f) {
    assert(std::fabs(actual - expected) <= tolerance);
}

void test_typical_vector() {
    const Tensor input = make_f32_tensor(Shape{2}, {3.0f, 4.0f});
    const TensorView input_view = input.view();

    auto norm_scalar = l2_norm(input_view, -1, false);
    assert(norm_scalar.has_value());
    const TensorView norm_scalar_view = std::as_const(*norm_scalar).view();
    assert(norm_scalar_view.layout.shape.empty());
    auto norm_val = read_f32(norm_scalar_view, Shape{});
    assert(norm_val.has_value());
    expect_close(*norm_val, 5.0f);

    auto norm_keep = l2_norm(input_view, 0, true);
    assert(norm_keep.has_value());
    const TensorView norm_keep_view = std::as_const(*norm_keep).view();
    assert((norm_keep_view.layout.shape == Shape{1}));
    auto norm_keep_val = read_f32(norm_keep_view, Shape{0});
    assert(norm_keep_val.has_value());
    expect_close(*norm_keep_val, 5.0f);

    const Tensor grad_scalar = make_f32_tensor(Shape{}, {2.0f});
    auto bwd_scalar = l2_norm_backward(input_view, grad_scalar.view(), -1, false, 0.0);
    assert(bwd_scalar.has_value());
    const TensorView bwd_scalar_view = std::as_const(*bwd_scalar).view();
    assert((bwd_scalar_view.layout.shape == Shape{2}));
    expect_close(*read_f32(bwd_scalar_view, Shape{0}), 1.2f);
    expect_close(*read_f32(bwd_scalar_view, Shape{1}), 1.6f);

    const Tensor grad_keep = make_f32_tensor(Shape{1}, {2.0f});
    auto bwd_keep = l2_norm_backward(input_view, grad_keep.view(), 0, true, 0.0);
    assert(bwd_keep.has_value());
    const TensorView bwd_keep_view = std::as_const(*bwd_keep).view();
    assert((bwd_keep_view.layout.shape == Shape{2}));
    expect_close(*read_f32(bwd_keep_view, Shape{0}), 1.2f);
    expect_close(*read_f32(bwd_keep_view, Shape{1}), 1.6f);

    const Tensor matrix = make_f32_tensor(Shape{2, 2}, {3.0f, 4.0f, 0.0f, 5.0f});
    const Tensor grad_mat = make_f32_tensor(Shape{2, 1}, {2.0f, -1.0f});
    auto bwd_mat = l2_norm_backward(matrix.view(), grad_mat.view(), 1, true, 0.0);
    assert(bwd_mat.has_value());
    const TensorView bwd_mat_view = std::as_const(*bwd_mat).view();
    assert((bwd_mat_view.layout.shape == Shape{2, 2}));
    expect_close(*read_f32(bwd_mat_view, Shape{0, 0}), 1.2f);
    expect_close(*read_f32(bwd_mat_view, Shape{0, 1}), 1.6f);
    expect_close(*read_f32(bwd_mat_view, Shape{1, 0}), 0.0f);
    expect_close(*read_f32(bwd_mat_view, Shape{1, 1}), -1.0f);
}

void test_zero_norm() {
    const Tensor zero_vec = make_f32_tensor(Shape{3}, {0.0f, 0.0f, 0.0f});
    auto norm_zero = l2_norm(zero_vec.view(), 0, false);
    assert(norm_zero.has_value());
    expect_close(*read_f32(std::as_const(*norm_zero).view(), Shape{}), 0.0f);

    const Tensor grad = make_f32_tensor(Shape{}, {3.5f});
    auto bwd_zero = l2_norm_backward(zero_vec.view(), grad.view(), 0, false, 0.0);
    assert(bwd_zero.has_value());
    const TensorView bwd_zero_view = std::as_const(*bwd_zero).view();
    for (std::size_t i = 0; i < 3; ++i) {
        expect_close(*read_f32(bwd_zero_view, Shape{i}), 0.0f);
    }

    const Tensor small_vec = make_f32_tensor(Shape{2}, {3e-4f, 4e-4f});
    auto bwd_eps = l2_norm_backward(small_vec.view(), grad.view(), -1, false, 1e-3);
    assert(bwd_eps.has_value());
    const TensorView bwd_eps_view = std::as_const(*bwd_eps).view();
    expect_close(*read_f32(bwd_eps_view, Shape{0}), 0.0f);
    expect_close(*read_f32(bwd_eps_view, Shape{1}), 0.0f);
}

void test_unsupported_dtype() {
    const Tensor input = make_f32_tensor(Shape{2}, {1.0f, 2.0f});
    const Tensor grad = make_f32_tensor(Shape{}, {1.0f});

    TensorView bad_input = input.view();
    bad_input.layout.dtype = static_cast<DType>(255);

    auto norm_res = l2_norm(bad_input, -1, false);
    assert(!norm_res.has_value());
    assert(norm_res.error().code == ErrorCode::dtype);

    auto bwd_input_res = l2_norm_backward(bad_input, grad.view(), -1, false, 0.0);
    assert(!bwd_input_res.has_value());
    assert(bwd_input_res.error().code == ErrorCode::dtype);

    TensorView bad_grad = grad.view();
    bad_grad.layout.dtype = static_cast<DType>(255);
    auto bwd_grad_res = l2_norm_backward(input.view(), bad_grad, -1, false, 0.0);
    assert(!bwd_grad_res.has_value());
    assert(bwd_grad_res.error().code == ErrorCode::dtype);
}

void test_borrowed_strides_and_cancellation() {
    auto storage = make_f32_tensor({2,4}, {99,3,99,4,99,0,99,0});
    auto layout = cx::tensor::slice(storage.layout(),1,1,4,2);
    assert(layout);
    TensorView view{*layout,storage.view().storage};
    auto seeds = make_f32_tensor({2,2}, {5,999,8,999});
    auto seed_layout = cx::tensor::slice(seeds.layout(),1,0,1);
    assert(seed_layout);
    TensorView seed{*seed_layout,seeds.view().storage};
    auto norms=l2_norm(view,-1,true);
    auto grads=l2_norm_backward(view,seed,-1,true);
    assert(norms && grads);
    assert(norms->shape()==Shape({2,1}) && grads->shape()==Shape({2,2}));
    expect_close(*read_f32(norms->view(),Shape{0,0}),5);
    expect_close(*read_f32(norms->view(),Shape{1,0}),0);
    expect_close(*read_f32(grads->view(),Shape{0,0}),3);
    expect_close(*read_f32(grads->view(),Shape{0,1}),4);
    expect_close(*read_f32(grads->view(),Shape{1,0}),0);
    expect_close(*read_f32(grads->view(),Shape{1,1}),0);
    assert(write_f32(storage.view(),Shape{0,1},42));
    assert(write_f32(seeds.view(),Shape{0,0},100));
    expect_close(*read_f32(norms->view(),Shape{0,0}),5);
    expect_close(*read_f32(grads->view(),Shape{0,0}),3);
    std::stop_source cancelled; cancelled.request_stop();
    auto f=l2_norm(view,-1,true,cancelled.get_token());
    assert(!f && f.error().code==ErrorCode::cancelled);
    auto b=l2_norm_backward(view,seed,-1,true,0,cancelled.get_token());
    assert(!b && b.error().code==ErrorCode::cancelled);
    auto truncated=TensorView{*layout,view.storage.first(sizeof(float))};
    assert(!l2_norm(truncated,-1,true));
    assert(!l2_norm_backward(truncated,seed,-1,true));
}

} // namespace

int main() {
    test_typical_vector();
    test_zero_norm();
    test_unsupported_dtype();
    test_borrowed_strides_and_cancellation();
    return 0;
}
