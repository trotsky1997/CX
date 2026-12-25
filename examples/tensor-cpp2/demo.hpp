// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/tensor.hpp>
#include <iostream>

namespace tensor_cpp2_demo {
inline cx::tensor::Result<cx::tensor::Tensor> input() {
    auto matrix=cx::tensor::Tensor::allocate(cx::tensor::DType::f32,{1,2});
    if(!matrix) return matrix;
    if(auto first=cx::tensor::write_f32(matrix->view(),cx::tensor::Shape{0,0},1.0f);!first)
        return std::unexpected(first.error());
    if(auto second=cx::tensor::write_f32(matrix->view(),cx::tensor::Shape{0,1},2.0f);!second)
        return std::unexpected(second.error());
    return matrix;
}
inline cx::tensor::Result<cx::tensor::Tensor> probabilities(const cx::tensor::Tensor& values) {
    using namespace cx::tensor;
    auto weights=Tensor::allocate(DType::f32,{2,2});
    if(!weights) return std::unexpected(weights.error());
    for(std::size_t i=0;i<2;++i)
        for(std::size_t j=0;j<2;++j)
            if(auto written=write_f32(weights->view(),Shape{i,j},i==j?1.0f:0.0f);!written) return std::unexpected(written.error());
    auto logits=matmul(values.view(),weights->view());
    if(!logits) return std::unexpected(logits.error());
    return softmax(logits->view(),1);
}
inline int infer(const cx::tensor::Tensor& values) {
    using namespace cx::tensor;
    auto output=probabilities(values);
    if(!output) return 1;
    for(std::size_t i=0;i<2;++i) {
        auto p=read_f32(output->view(),Shape{0,i});
        if(!p) return 1;
        std::cout<<*p<<'\n';
    }
    return 0;
}
}
