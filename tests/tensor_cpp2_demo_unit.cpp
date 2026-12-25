// SPDX-License-Identifier: Apache-2.0
#include "../examples/tensor-cpp2/demo.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
int main() {
    using namespace cx::tensor;
    auto x=tensor_cpp2_demo::input();assert(x);
    auto p=tensor_cpp2_demo::probabilities(*x);assert(p);
    assert(p->shape()==(Shape{1,2}));
    const double q=1/(1+std::exp(-1.));
    assert(std::abs(*read_f32(p->view(),Shape{0,0})-(1-q))<1e-6);
    assert(std::abs(*read_f32(p->view(),Shape{0,1})-q)<1e-6);
    auto bad=Tensor::zeros(DType::f32,{1,3});assert(bad);
    auto failure=tensor_cpp2_demo::probabilities(*bad);
    assert(!failure&&failure.error().code==ErrorCode::incompatible_shape);
    assert(write_f32(x->view(),Shape{0,1},99));
    assert(std::abs(*read_f32(p->view(),Shape{0,1})-q)<1e-6);
    std::puts("instrumentation: C++ helper boundary uses actual owning Tensor matmul/softmax; shape error and output owner survive input mutation");
}
