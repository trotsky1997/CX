#include <cx/tensor/cuda_batch_norm.hpp>
#include <cx/tensor/cuda_buffer.hpp>
#include <array>
#include <cassert>
#include <cmath>
#include <cstring>
using namespace cx::tensor;
int main(){
    auto count=cuda_device_count();if(!count||*count==0)return 0;
    auto input=Tensor::allocate(DType::f32,{2,1,1,2}),scale=Tensor::allocate(DType::f32,{1}),bias=Tensor::allocate(DType::f32,{1});
    assert(input&&scale&&bias);
    std::array<float,4> values{1,3,5,7};
    const float one=1,zero=0;
    std::memcpy(input->view().storage.data(),values.data(),sizeof values);
    std::memcpy(scale->view().storage.data(),&one,sizeof one);
    std::memcpy(bias->view().storage.data(),&zero,sizeof zero);
    auto trained=cuda_batch_norm_training(input->view(),scale->view(),bias->view(),0.01f);assert(trained);
    auto mean=read_f32(trained->mean.view(),Shape{0});assert(mean&&std::abs(*mean-4)<1e-5);
    auto inferred=cuda_batch_norm_inference(input->view(),scale->view(),bias->view(),trained->mean.view(),trained->variance.view(),0.01f);
    assert(inferred);
    auto first=read_f32(inferred->view(),Shape{0,0,0,0});assert(first&&std::abs(*first+3/std::sqrt(5.01f))<1e-5);
}
