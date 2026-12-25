// SPDX-License-Identifier: Apache-2.0
#include "batch_norm.hpp"
#include "cpu_detail.hpp"
#include <cmath>
#include <cstring>
#include <vector>

namespace cx::tensor {
namespace {
Result<void> parameter(TensorView value,std::size_t channels) {
    if(value.shape()!=Shape{channels})return detail::fail(ErrorCode::invalid_shape,"Expected a channel parameter vector");
    return detail::f32_view(value);
}
float get(TensorView value,std::size_t i) {
    float result;std::memcpy(&result,value.storage.data()+i*sizeof(float),sizeof result);return result;
}
void put(Tensor& value,std::size_t i,float number) {
    std::memcpy(value.view().storage.data()+i*sizeof(float),&number,sizeof number);
}
bool finite(TensorView value,std::size_t count) {
    for(std::size_t i=0;i<count;++i)if(!std::isfinite(get(value,i)))return false;
    return true;
}
Result<void> input_shape(TensorView input,float epsilon) {
    if(auto checked=detail::f32_view(input);!checked)return checked;
    if(input.shape().size()<2||!input.shape()[1])return detail::fail(ErrorCode::invalid_shape,"Expected rank >=2 and positive channel count");
    if(!std::isfinite(epsilon)||epsilon<0)return detail::fail(ErrorCode::invalid_data,"Invalid normalization epsilon");
    return {};
}
}
Result<Tensor> batch_norm_inference(TensorView input,TensorView scale,TensorView bias,
    TensorView mean,TensorView variance,float epsilon) {
    return detail::guard([&]()->Result<Tensor>{
        if(auto r=input_shape(input,epsilon);!r)return std::unexpected(r.error());
        const auto& shape=input.shape();const auto channels=shape[1];
        for(auto v:{scale,bias,mean,variance})if(auto r=parameter(v,channels);!r)return std::unexpected(r.error());
        auto x=pack(input),s=pack(scale),b=pack(bias),m=pack(mean),v=pack(variance);
        if(!x)return std::unexpected(x.error());if(!s)return std::unexpected(s.error());
        if(!b)return std::unexpected(b.error());if(!m)return std::unexpected(m.error());if(!v)return std::unexpected(v.error());
        const auto size=elements(shape);if(!size)return std::unexpected(size.error());
        if(!finite(x->view(),*size)||!finite(s->view(),channels)||!finite(b->view(),channels)||
           !finite(m->view(),channels)||!finite(v->view(),channels))
            return detail::fail(ErrorCode::invalid_data,"Nonfinite batch normalization value");
        auto output=Tensor::allocate(DType::f32,shape);if(!output)return output;
        std::vector<double> denominator(channels);
        for(std::size_t c=0;c<channels;++c){
            const auto var=get(v->view(),c);
            if(var<0||(*size&&var==0&&epsilon==0))return detail::fail(ErrorCode::invalid_data,"Invalid batch normalization variance");
            denominator[c]=std::sqrt(static_cast<double>(var)+epsilon);
        }
        if(!*size)return output;
        const auto spatial=*size/shape[0]/channels;
        for(std::size_t i=0;i<*size;++i){
            const auto c=(i/spatial)%channels;
            const auto normalized=(static_cast<double>(get(x->view(),i))-get(m->view(),c))/denominator[c];
            put(*output,i,static_cast<float>(normalized*get(s->view(),c)+get(b->view(),c)));
        }
        return output;
    });
}
Result<BatchNormTrainingResult> batch_norm_training(TensorView input,TensorView scale,TensorView bias,float epsilon){
    return detail::guard([&]()->Result<BatchNormTrainingResult>{
        if(auto checked=input_shape(input,epsilon);!checked)return std::unexpected(checked.error());
        const auto& shape=input.shape();const auto channels=shape[1];
        if(auto r=parameter(scale,channels);!r)return std::unexpected(r.error());
        if(auto r=parameter(bias,channels);!r)return std::unexpected(r.error());
        auto count=elements(shape);if(!count)return std::unexpected(count.error());
        if(!*count)return detail::fail(ErrorCode::invalid_shape,"Cannot estimate statistics from an empty batch");
        auto x=pack(input);if(!x)return std::unexpected(x.error());
        if(!finite(x->view(),*count))return detail::fail(ErrorCode::invalid_data,"Nonfinite batch normalization input");
        auto mean=Tensor::allocate(DType::f32,{channels}),variance=Tensor::allocate(DType::f32,{channels});
        if(!mean)return std::unexpected(mean.error());if(!variance)return std::unexpected(variance.error());
        const auto spatial=*count/shape[0]/channels;
        for(std::size_t c=0;c<channels;++c){
            double sum=0,correction=0;std::size_t seen=0;
            for(std::size_t n=0;n<shape[0];++n)for(std::size_t i=0;i<spatial;++i){
                const double value=get(x->view(),(n*channels+c)*spatial+i);
                const double next=sum+value;
                correction+=std::abs(sum)>=std::abs(value)?(sum-next)+value:(value-next)+sum;
                sum=next;++seen;
            }
            const double mu=(sum+correction)/static_cast<double>(seen);
            double m2=0;
            for(std::size_t n=0;n<shape[0];++n)for(std::size_t i=0;i<spatial;++i){
                const double delta=static_cast<double>(get(x->view(),(n*channels+c)*spatial+i))-mu;
                m2+=delta*delta;
            }
            put(*mean,c,static_cast<float>(mu));put(*variance,c,static_cast<float>(m2/seen));
        }
        auto output=batch_norm_inference(x->view(),scale,bias,mean->view(),variance->view(),epsilon);
        if(!output)return std::unexpected(output.error());
        return BatchNormTrainingResult(std::move(*output),std::move(*mean),std::move(*variance));
    });
}
}
