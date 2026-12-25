// SPDX-License-Identifier: Apache-2.0
#include "optimizer.hpp"
#include "cpu_detail.hpp"
#include <cmath>
#include <limits>
namespace cx::tensor {
namespace {
Result<void> pair_status(TensorView parameters,TensorView gradient){if(auto status=detail::f32_view(parameters);!status)return std::unexpected(status.error());if(auto status=detail::f32_view(gradient);!status)return std::unexpected(status.error());if(parameters.layout.shape!=gradient.layout.shape)return detail::fail(ErrorCode::incompatible_shape,"Optimizer parameter and gradient shapes differ");return {};}
bool hyper(float learning_rate,float decay){return std::isfinite(learning_rate)&&learning_rate>=0&&std::isfinite(decay)&&decay>=0;}
bool f32_result(double value){return std::isfinite(value)&&std::abs(value)<=std::numeric_limits<float>::max();}
}
AdamW::AdamW(Tensor first,Tensor second,float learning_rate,float beta1,float beta2,float epsilon,float weight_decay)noexcept:first_moment_(std::move(first)),second_moment_(std::move(second)),beta1_(beta1),beta2_(beta2),epsilon_(epsilon),weight_decay_(weight_decay),learning_rate_(learning_rate){}
Result<AdamW> AdamW::create(TensorView parameters,float learning_rate,float beta1,float beta2,float epsilon,float weight_decay){return detail::guard([&]()->Result<AdamW>{
    if(auto status=detail::f32_view(parameters);!status)return std::unexpected(status.error());if(!hyper(learning_rate,weight_decay)||!std::isfinite(beta1)||!std::isfinite(beta2)||beta1<0||beta1>=1||beta2<0||beta2>=1||!std::isfinite(epsilon)||epsilon<=0)return detail::fail(ErrorCode::invalid_data,"AdamW hyperparameters are invalid");
    auto first=Tensor::zeros(DType::f32,parameters.layout.shape),second=Tensor::zeros(DType::f32,parameters.layout.shape);if(!first)return std::unexpected(first.error());if(!second)return std::unexpected(second.error());return AdamW(std::move(*first),std::move(*second),learning_rate,beta1,beta2,epsilon,weight_decay);
});}
Result<AdamW> AdamW::from_state(Tensor first,Tensor second,std::size_t completed_steps,float learning_rate,float beta1,float beta2,float epsilon,float weight_decay){return detail::guard([&]()->Result<AdamW>{
    if(!hyper(learning_rate,weight_decay)||!std::isfinite(beta1)||!std::isfinite(beta2)||beta1<0||beta1>=1||beta2<0||beta2>=1||!std::isfinite(epsilon)||epsilon<=0)return detail::fail(ErrorCode::invalid_data,"AdamW hyperparameters are invalid");
    if(auto status=pair_status(first.view(),second.view());!status)return std::unexpected(status.error());auto count=elements(first.shape());if(!count)return std::unexpected(count.error());for(std::size_t i=0;i<*count;++i){auto a=detail::linear(first.view(),i),b=detail::linear(second.view(),i);if(!a)return std::unexpected(a.error());if(!b)return std::unexpected(b.error());if(!std::isfinite(*a)||!std::isfinite(*b)||*b<0)return detail::fail(ErrorCode::invalid_data,"AdamW restored moments must be finite with nonnegative second moments");if(completed_steps==0&&(*a!=0||*b!=0))return detail::fail(ErrorCode::invalid_data,"AdamW zero completed steps require zero initialized moments");}
    AdamW result(std::move(first),std::move(second),learning_rate,beta1,beta2,epsilon,weight_decay);result.step_=completed_steps;return result;
});}
Result<AdamW> AdamW::clone() const {
    return detail::guard([&]() -> Result<AdamW> {
        auto first=first_moment_.clone(); if (!first) return std::unexpected(first.error());
        auto second=second_moment_.clone(); if (!second) return std::unexpected(second.error());
        AdamW snapshot(std::move(*first),std::move(*second),learning_rate_,beta1_,beta2_,epsilon_,weight_decay_);
        snapshot.step_=step_;
        return snapshot;
    });
}
Result<Tensor> AdamW::step(TensorView parameters,TensorView gradient) {
    return step(parameters, gradient, learning_rate_);
}
Result<Tensor> AdamW::step(TensorView parameters,TensorView gradient,float learning_rate){return detail::guard([&]()->Result<Tensor>{
    if(!hyper(learning_rate,weight_decay_))return detail::fail(ErrorCode::invalid_data,"AdamW learning rate is invalid");
    if(auto status=pair_status(parameters,gradient);!status)return std::unexpected(status.error());if(auto status=detail::f32_view(first_moment_.view());!status)return std::unexpected(status.error());if(auto status=detail::f32_view(second_moment_.view());!status)return std::unexpected(status.error());if(parameters.layout.shape!=first_moment_.shape()||parameters.layout.shape!=second_moment_.shape())return detail::fail(ErrorCode::incompatible_shape,"AdamW state shape differs from parameters");if(step_==std::numeric_limits<std::size_t>::max())return detail::fail(ErrorCode::overflow,"AdamW step counter overflows");
    auto first=Tensor::allocate(DType::f32,parameters.layout.shape),second=Tensor::allocate(DType::f32,parameters.layout.shape),output=Tensor::allocate(DType::f32,parameters.layout.shape);if(!first)return std::unexpected(first.error());if(!second)return std::unexpected(second.error());if(!output)return std::unexpected(output.error());auto count=elements(parameters.layout.shape);if(!count)return std::unexpected(count.error());const auto next=step_+1;const double c1=1-std::pow(static_cast<double>(beta1_),static_cast<double>(next)),c2=1-std::pow(static_cast<double>(beta2_),static_cast<double>(next));
    for(std::size_t i=0;i<*count;++i){auto index=index_from_linear(parameters.layout.shape,i);auto p=read_f32(parameters,index),g=read_f32(gradient,index),m=read_f32(first_moment_.view(),index),v=read_f32(second_moment_.view(),index);if(!p)return std::unexpected(p.error());if(!g)return std::unexpected(g.error());if(!m)return std::unexpected(m.error());if(!v)return std::unexpected(v.error());if(!std::isfinite(*p)||!std::isfinite(*g))return detail::fail(ErrorCode::invalid_data,"AdamW parameters and gradients must be finite");
        const double nm=static_cast<double>(beta1_)*(*m)+(1-static_cast<double>(beta1_))*(*g),nv=static_cast<double>(beta2_)*(*v)+(1-static_cast<double>(beta2_))*static_cast<double>(*g)*(*g);const double value=static_cast<double>(*p)*(1-static_cast<double>(learning_rate)*weight_decay_)-static_cast<double>(learning_rate)*(nm/c1)/(std::sqrt(nv/c2)+epsilon_);
        if(!f32_result(nm)||!f32_result(nv)||!f32_result(value))return detail::fail(ErrorCode::overflow,"AdamW state or result is outside finite f32");auto a=write_f32(first->view(),index,static_cast<float>(nm)),b=write_f32(second->view(),index,static_cast<float>(nv)),c=write_f32(output->view(),index,static_cast<float>(value));if(!a)return std::unexpected(a.error());if(!b)return std::unexpected(b.error());if(!c)return std::unexpected(c.error());}
    first_moment_=std::move(*first);second_moment_=std::move(*second);step_=next;return std::move(*output);
});}
Result<Tensor> sgd(TensorView parameters,TensorView gradient,float learning_rate,float weight_decay){return detail::guard([&]()->Result<Tensor>{
    if(auto status=pair_status(parameters,gradient);!status)return std::unexpected(status.error());if(!hyper(learning_rate,weight_decay))return detail::fail(ErrorCode::invalid_data,"SGD hyperparameters are invalid");auto output=Tensor::allocate(DType::f32,parameters.layout.shape);if(!output)return std::unexpected(output.error());auto count=elements(parameters.layout.shape);if(!count)return std::unexpected(count.error());
    for(std::size_t i=0;i<*count;++i){auto index=index_from_linear(parameters.layout.shape,i);auto p=read_f32(parameters,index),g=read_f32(gradient,index);if(!p)return std::unexpected(p.error());if(!g)return std::unexpected(g.error());if(!std::isfinite(*p)||!std::isfinite(*g))return detail::fail(ErrorCode::invalid_data,"SGD parameters and gradients must be finite");const double value=static_cast<double>(*p)-static_cast<double>(learning_rate)*(static_cast<double>(*g)+static_cast<double>(weight_decay)*(*p));if(!f32_result(value))return detail::fail(ErrorCode::overflow,"SGD result is outside finite f32");auto result=write_f32(output->view(),index,static_cast<float>(value));if(!result)return std::unexpected(result.error());}return std::move(*output);
});}
}
