// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/tensor/tensor.hpp>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <span>
namespace tensor_test {
inline void require(bool value,const char* expression){if(!value){std::fprintf(stderr,"Failed: %s\n",expression);std::abort();}}
inline cx::tensor::Tensor make(cx::tensor::Shape shape,std::initializer_list<float> values){auto count=cx::tensor::elements(shape);require(count&&*count==values.size(),"fixture element count");auto tensor=cx::tensor::Tensor::allocate(cx::tensor::DType::f32,std::move(shape));require(static_cast<bool>(tensor),"fixture allocation");std::size_t i=0;auto view=tensor->view();for(auto value:values){auto index=cx::tensor::index_from_linear(view.layout.shape,i++);require(static_cast<bool>(cx::tensor::write_f32(view,index,value)),"fixture write");}return std::move(*tensor);}
inline float at(cx::tensor::TensorView value,std::initializer_list<std::size_t> index){auto scalar=cx::tensor::read_f32(value,std::span(index.begin(),index.size()));require(static_cast<bool>(scalar),"read fixture index");return *scalar;}
inline bool near(float a,float b,float tolerance=1e-5f){return std::abs(a-b)<=tolerance;}
}
#define REQUIRE(...) ::tensor_test::require(static_cast<bool>((__VA_ARGS__)),#__VA_ARGS__)
