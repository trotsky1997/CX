// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/tensor.hpp>
#include <array>
#include <iostream>

namespace training {
using namespace cx::tensor;
inline Result<Tensor> input() {
    auto tensor=Tensor::allocate(DType::f32,{2,3});
    if(!tensor)return tensor;
    const std::array<float,6> values{-1,2,0.5f,1.5f,-0.25f,3};
    for(std::size_t i=0;i<values.size();++i) {
        auto status=write_f32(tensor->view(),Shape{i/3,i%3},values[i]);
        if(!status)return std::unexpected(status.error());
    }
    return tensor;
}
inline Result<LossResult> loss(const Tensor& input) {
    auto logits=activate(input.view(),ActivationOp::sigmoid);
    if(!logits)return std::unexpected(logits.error());
    constexpr std::array<std::size_t,2> labels{0,2};
    LabelSmoothedCrossEntropyOptions options;
    options.smoothing=0.1f;
    return label_smoothed_cross_entropy(logits->view(),labels,options);
}
inline int report(const Tensor& original,const LossResult& loss) {
    auto gradient=activation_backward(original.view(),loss.gradient.view(),ActivationOp::sigmoid);
    if(!gradient)return 1;
    auto selected=read_f32(gradient->view(),Shape{0,0});
    if(!selected)return 1;
    std::cout<<"Smoothed loss: "<<loss.value<<"\nFirst parameter gradient: "<<*selected<<'\n';
    return 0;
}
}
