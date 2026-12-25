// SPDX-License-Identifier: Apache-2.0
#include "loss.hpp"
#include "cpu_detail.hpp"
#include <cmath>
#include <algorithm>
#include <limits>
namespace cx::tensor {
Result<LossResult> cross_entropy_scaled(TensorView logits,std::span<const std::size_t> labels,CrossEntropyOptions options,float upstream){return detail::guard([&]()->Result<LossResult>{
    if(auto status=detail::f32_view(logits);!status)return std::unexpected(status.error());const auto& shape=logits.layout.shape;if(shape.size()!=2||!shape[1]||labels.size()!=shape[0])return detail::fail(ErrorCode::invalid_shape,"Cross entropy requires [rows, classes] and one label per row");
    if(options.nonfinite_policy!=NonfiniteLogitsPolicy::error||(options.empty_policy!=EmptyLossPolicy::error&&options.empty_policy!=EmptyLossPolicy::zero))return detail::fail(ErrorCode::unsupported,"Unknown cross entropy policy");std::size_t active=0;
    for(auto label:labels){if(options.ignored_id&&label==*options.ignored_id)continue;if(label>=shape[1])return detail::fail(ErrorCode::index,"Cross entropy label is outside classes");++active;}
    auto gradient=Tensor::zeros(DType::f32,shape);if(!gradient)return std::unexpected(gradient.error());double loss=0;
    for(std::size_t row=0;row<shape[0];++row){double maximum=-std::numeric_limits<double>::infinity();for(std::size_t column=0;column<shape[1];++column){auto value=read_f32(logits,Shape{row,column});if(!value)return std::unexpected(value.error());if(!std::isfinite(*value))return detail::fail(ErrorCode::invalid_data,"Cross entropy logits must be finite");maximum=std::max(maximum,static_cast<double>(*value));}
        if(options.ignored_id&&labels[row]==*options.ignored_id)continue;double denominator=0,other=0;for(std::size_t column=0;column<shape[1];++column){auto value=read_f32(logits,Shape{row,column});if(!value)return std::unexpected(value.error());const double weight=std::exp(static_cast<double>(*value)-maximum);denominator+=weight;if(column!=labels[row])other+=weight;}auto target=read_f32(logits,Shape{row,labels[row]});if(!target)return std::unexpected(target.error());loss+=maximum==*target?std::log1p(other):maximum-*target+std::log(denominator);
        for(std::size_t column=0;column<shape[1];++column){auto value=read_f32(logits,Shape{row,column});if(!value)return std::unexpected(value.error());const double numerator=column==labels[row]?-other:std::exp(static_cast<double>(*value)-maximum);const double derivative=(numerator/denominator/static_cast<double>(active))*static_cast<double>(upstream);auto written=write_f32(gradient->view(),Shape{row,column},static_cast<float>(derivative));if(!written)return std::unexpected(written.error());}}
    if(!active){if(options.empty_policy==EmptyLossPolicy::error)return detail::fail(ErrorCode::invalid_shape,"Cross entropy has no active labels");return LossResult{0,std::move(*gradient)};}
    loss/=static_cast<double>(active);if(!std::isfinite(loss)||loss>std::numeric_limits<float>::max())return detail::fail(ErrorCode::overflow,"Cross entropy loss is outside finite f32");return LossResult{static_cast<float>(loss),std::move(*gradient)};
});}
Result<LossResult> cross_entropy(TensorView logits,std::span<const std::size_t> labels,CrossEntropyOptions options){
    return cross_entropy_scaled(logits,labels,options,1.0f);
}
Result<LossResult> mean_squared_error(TensorView prediction,TensorView target){return detail::guard([&]()->Result<LossResult>{
    if(auto status=detail::f32_view(prediction);!status)return std::unexpected(status.error());if(auto status=detail::f32_view(target);!status)return std::unexpected(status.error());if(prediction.layout.shape!=target.layout.shape)return detail::fail(ErrorCode::incompatible_shape,"MSE input shapes differ");auto count=elements(prediction.layout.shape);if(!count)return std::unexpected(count.error());if(!*count)return detail::fail(ErrorCode::invalid_shape,"MSE input is empty");auto gradient=Tensor::allocate(DType::f32,prediction.layout.shape);if(!gradient)return std::unexpected(gradient.error());double sum=0;
    for(std::size_t i=0;i<*count;++i){auto index=index_from_linear(prediction.layout.shape,i);auto a=read_f32(prediction,index),b=read_f32(target,index);if(!a)return std::unexpected(a.error());if(!b)return std::unexpected(b.error());if(!std::isfinite(*a)||!std::isfinite(*b))return detail::fail(ErrorCode::invalid_data,"MSE inputs must be finite");const double difference=static_cast<double>(*a)-*b,derivative=2*difference/static_cast<double>(*count);sum+=difference*difference;if(std::abs(derivative)>std::numeric_limits<float>::max())return detail::fail(ErrorCode::overflow,"MSE gradient is outside finite f32");auto written=write_f32(gradient->view(),index,static_cast<float>(derivative));if(!written)return std::unexpected(written.error());}
    const auto value=sum/static_cast<double>(*count);if(!std::isfinite(value)||value>std::numeric_limits<float>::max())return detail::fail(ErrorCode::overflow,"MSE loss is outside finite f32");return LossResult{static_cast<float>(value),std::move(*gradient)};
});}
}
