// SPDX-License-Identifier: Apache-2.0
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <iostream>
#include <utility>
#include <vector>
#ifdef CX_TENSOR_MODULE_SIDE
import cx.tensor;
#else
#include <cx/tensor.hpp>
#endif

namespace {
using namespace cx::tensor;
void require(bool value,const char* context) {
    if(!value){std::cerr<<context<<'\n';std::exit(1);}
}
template<class T>T take(Result<T> value){
    if(!value){std::cerr<<value.error().message<<'\n';std::exit(1);}
    return std::move(*value);
}
Tensor make(Shape shape,std::initializer_list<float> values) {
    auto t=take(Tensor::allocate(DType::f32,shape));
    require(take(elements(shape))==values.size(),"fixture shape");
    std::size_t i=0;
    for(float v:values)require(bool(write_f32(t.view(),index_from_linear(shape,i++),v)),"fixture input");
    return t;
}
void expect(const Tensor& t,Shape shape,std::initializer_list<float> values) {
    require(t.shape()==shape&&t.dtype()==DType::f32,"result shape/dtype");
    require(take(elements(shape))==values.size(),"fixture result length");
    std::size_t i=0;
    for(float v:values)require(std::abs(take(read_f32(t.view(),index_from_linear(shape,i++)))-v)<1e-6f,"result value");
}
}

int main() {
    auto image=make({1,1,3,3},{1,2,3,4,5,6,7,8,9});
    Pool2dOptions pool;pool.kernel_h=2;pool.kernel_w=2;
    auto maximum=take(max_pool2d(image.view(),pool));
    auto average=take(average_pool2d(image.view(),pool));
    expect(maximum,{1,1,2,2},{5,6,8,9});
    expect(average,{1,1,2,2},{3,4,6,7});
    pool.padding_top=1;pool.padding_left=1;pool.count_include_pad=true;
    auto padded=take(average_pool2d(image.view(),pool));
    require(take(read_f32(padded.view(),Shape{0,0,0,0}))==.25f,"pool includes pad");
    pool.kernel_h=0;require(!pool2d_shape(image.shape(),pool),"invalid pooling shape");

    auto small=make({1,1,1,2},{1,2}),weight=make({1,1,1,2},{3,4}),bias=make({1},{1});
    ConvTranspose2DOptions conv;conv.max_bytes=12;
    auto shape=take(conv_transpose2d_shape(small.shape(),weight.shape(),conv));
    require(shape==Shape{1,1,1,3},"conv transpose shape");
    auto transposed=take(conv_transpose2d(small.view(),weight.view(),conv,TensorView(bias.view())));
    expect(transposed,shape,{4,11,9});
    conv.max_bytes=11;require(!conv_transpose2d(small.view(),weight.view(),conv,TensorView(bias.view())),"conv output budget");

    auto channels=make({1,2,1,2},{1,3,10,14});
    auto scale=make({2},{1,2}),shift=make({2},{0,1});
    auto mean=make({2},{2,12}),variance=make({2},{1,4});
    auto group=take(group_norm(channels.view(),2,scale.view(),shift.view(),0));
    expect(group,channels.shape(),{-1,1,-1,3});
    auto inference=take(batch_norm_inference(channels.view(),scale.view(),shift.view(),mean.view(),variance.view(),0));
    expect(inference,channels.shape(),{-1,1,-1,3});
    auto training=take(batch_norm_training(channels.view(),scale.view(),shift.view(),0));
    expect(training.output,channels.shape(),{-1,1,-1,3});
    expect(training.mean,{2},{2,12});expect(training.variance,{2},{1,4});
    require(bool(write_f32(channels.view(),Shape{0,0,0,0},99)),"mutate source");
    expect(training.output,{1,2,1,2},{-1,1,-1,3});
    require(bool(write_f32(training.mean.view(),Shape{0},99)),"mutate owned mean");
    expect(training.variance,{2},{1,4});
    require(!group_norm(channels.view(),3,scale.view(),shift.view(),0),"invalid group count");

    auto values=make({3},{3,1,2});
    constexpr std::size_t item=sizeof(float)+sizeof(std::int64_t);
    auto sorted=take(cx::tensor::sort(values.view(),0,SortOrder::ascending,3*item));
    expect(sorted.values,{3},{1,2,3});
    require(sorted.indices.values.size()==3&&sorted.indices.values[0]==1&&sorted.indices.values[1]==2&&sorted.indices.values[2]==0,"sort axis indices");
    auto top=take(top_k(values.view(),0,2,TopKMode::largest,2*item));
    expect(top.values,{2},{3,2});
    require(top.indices.values.size()==2&&top.indices.values[0]==0&&top.indices.values[1]==2,"top-k indices");
    auto short_budget=top_k(values.view(),0,2,TopKMode::largest,2*item-1);
    require(!short_budget&&short_budget.error().code==ErrorCode::allocation,"result byte budget");
    require(bool(write_f32(values.view(),Shape{0},99)),"mutate sort source");
    expect(top.values,{2},{3,2});
    auto logits=make({3},{0,0,0});SamplingOptions sampling;sampling.top_k=2;
    auto first=take(sample(logits.view(),0,sampling)),last=take(sample(logits.view(),1,sampling));
    require(first.id==0&&last.id==1&&first.probability==.5&&last.probability==.5,"sample boundaries");
    sampling.top_p=.4;auto nucleus=take(sample(logits.view(),.9,sampling));
    require(nucleus.id==0&&nucleus.probability==1,"nucleus sample");
    require(!sample(logits.view(),-1,sampling),"invalid sample variate");
    auto owner=make({1,1,2,4},{1,99,2,99,3,99,4,99});
    TensorView borrowed=owner.view();borrowed.layout.shape[3]=2;borrowed.layout.strides[3]*=2;
    Pool2dOptions strided_pool;strided_pool.kernel_h=2;strided_pool.kernel_w=2;
    auto strided_avg=take(average_pool2d(borrowed,strided_pool));
    auto strided_max=take(max_pool2d(borrowed,strided_pool));
    expect(strided_avg,{1,1,1,1},{2.5f});expect(strided_max,{1,1,1,1},{4});
    auto ordering=make({6},{2,99,2,99,1,99});
    TensorView strided_sort=ordering.view();strided_sort.layout.shape[0]=3;strided_sort.layout.strides[0]*=2;
    auto tied=take(cx::tensor::sort(strided_sort,0,SortOrder::ascending,3*item));
    expect(tied.values,{3},{1,2,2});
    require(tied.indices.values==std::vector<std::int64_t>{2,0,1},"stable ties");
    require(bool(write_f32(owner.view(),Shape{0,0,0,0},99)),"mutate pool source");
    require(bool(write_f32(ordering.view(),Shape{0},99)),"mutate strided sort source");
    expect(strided_avg,{1,1,1,1},{2.5f});expect(strided_max,{1,1,1,1},{4});
    expect(tied.values,{3},{1,2,2});
    require(tied.indices.values==std::vector<std::int64_t>{2,0,1},"own indices");
    std::cout<<"instrumentation: public native strided pool and stable sort tied indices remain independent after source mutation\n";
#ifdef CX_TENSOR_DIRECT_SDK
    std::cout<<"direct SDK cx-tensor spatial/norm/sort/sampling consumer PASS\n";
#else
    std::cout<<"installed cx-tensor spatial/norm/sort/sampling consumer PASS\n";
#endif
}
