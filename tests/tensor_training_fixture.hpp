// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/tensor/tensor.hpp>
#include <cmath>
#include <initializer_list>
#include <span>
#include <stdexcept>

namespace tensor_test {
inline void require(bool condition,const char* message) { if(!condition)throw std::runtime_error(message); }
inline cx::tensor::Tensor fixture(cx::tensor::Shape shape,std::initializer_list<float> values) {
    auto result=cx::tensor::Tensor::from_bytes(cx::tensor::DType::f32,std::move(shape),
        std::as_bytes(std::span(values.begin(),values.size())));
    if(!result)throw std::runtime_error(result.error().message);
    return std::move(*result);
}
inline float at(cx::tensor::TensorView view,std::size_t index) {
    auto result=cx::tensor::read_f32(view,cx::tensor::index_from_linear(view.shape(),index));
    if(!result)throw std::runtime_error(result.error().message);
    return *result;
}
inline float at(const cx::tensor::Tensor& tensor,std::size_t index){return at(tensor.view(),index);}
inline void close(float actual,float expected,float tolerance=3e-5f){require(std::abs(actual-expected)<tolerance,"tensor value mismatch");}
} // namespace tensor_test
