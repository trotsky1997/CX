#include "cuda_batch_norm.hpp"
#include "cpu_detail.hpp"
#include <array>
#include <cmath>
#include <cstring>
extern "C" int cx_tensor_cuda_batch_norm_raw(const float*,const float*,const float*,float*,float*,float*,
    std::size_t,std::size_t,std::size_t,float,bool,char*,std::size_t);
namespace cx::tensor {
namespace {
float scalar(TensorView t,std::size_t i){float v;std::memcpy(&v,t.storage.data()+i*sizeof(float),sizeof v);return v;}
bool finite(TensorView t,std::size_t n){for(std::size_t i=0;i<n;++i)if(!std::isfinite(scalar(t,i)))return false;return true;}
const float* data(const Tensor& t){return reinterpret_cast<const float*>(t.view().storage.data());}
float* data(Tensor& t){return reinterpret_cast<float*>(t.view().storage.data());}
Result<BatchNormTrainingResult> run(TensorView input,TensorView scale,TensorView bias,
    TensorView mean,TensorView variance,float epsilon,bool training) {
    if(auto c=detail::f32_view(input);!c)return std::unexpected(c.error());
    if(input.shape().size()<2||!input.shape()[1]||!std::isfinite(epsilon)||epsilon<0)
        return detail::fail(ErrorCode::invalid_data,"Invalid CUDA batch normalization shape or epsilon");
    const auto channels=input.shape()[1];
    auto count=elements(input.shape());if(!count)return std::unexpected(count.error());
    if(training&&!*count)return detail::fail(ErrorCode::invalid_shape,"Cannot estimate statistics from an empty batch");
    for(auto t:{scale,bias})if(t.shape()!=Shape{channels}||t.dtype()!=DType::f32)
        return detail::fail(ErrorCode::invalid_shape,"Invalid CUDA batch normalization affine vector");
    if(!training&&(mean.shape()!=Shape{channels}||variance.shape()!=Shape{channels}||
                   mean.dtype()!=DType::f32||variance.dtype()!=DType::f32))
        return detail::fail(ErrorCode::invalid_shape,"Invalid CUDA batch normalization statistic vector");
    auto x=pack(input),s=pack(scale),b=pack(bias);
    if(!x)return std::unexpected(x.error());if(!s)return std::unexpected(s.error());if(!b)return std::unexpected(b.error());
    auto m=training?Tensor::allocate(DType::f32,{channels}):pack(mean);
    auto v=training?Tensor::allocate(DType::f32,{channels}):pack(variance);
    auto y=Tensor::allocate(DType::f32,input.shape());
    if(!m)return std::unexpected(m.error());if(!v)return std::unexpected(v.error());if(!y)return std::unexpected(y.error());
    if(!finite(x->view(),*count)||!finite(s->view(),channels)||!finite(b->view(),channels)||
       (!training&&(!finite(m->view(),channels)||!finite(v->view(),channels))))
        return detail::fail(ErrorCode::invalid_data,"Nonfinite CUDA batch normalization value");
    if(!training)for(std::size_t i=0;i<channels;++i)if(scalar(v->view(),i)<0||(*count&&scalar(v->view(),i)==0&&epsilon==0))
        return detail::fail(ErrorCode::invalid_data,"Invalid CUDA batch normalization variance");
    if(*count){
        std::array<char,512> message{};
        const auto n=input.shape()[0],spatial=*count/n/channels;
        auto status=cx_tensor_cuda_batch_norm_raw(data(*x),data(*s),data(*b),data(*m),data(*v),data(*y),
            n,channels,spatial,epsilon,training,message.data(),message.size());
        if(status)return detail::fail(status==2?ErrorCode::invalid_data:ErrorCode::device,message.data());
    }
    return BatchNormTrainingResult(std::move(*y),std::move(*m),std::move(*v));
}
}
Result<Tensor> cuda_batch_norm_inference(TensorView input,TensorView scale,TensorView bias,
    TensorView mean,TensorView variance,float epsilon){
    return detail::guard([&]()->Result<Tensor>{
        auto result=run(input,scale,bias,mean,variance,epsilon,false);
        if(!result)return std::unexpected(result.error());return std::move(result->output);
    });
}
Result<BatchNormTrainingResult> cuda_batch_norm_training(TensorView input,TensorView scale,TensorView bias,float epsilon){
    return detail::guard([&]()->Result<BatchNormTrainingResult>{return run(input,scale,bias,scale,bias,epsilon,true);});
}
}
