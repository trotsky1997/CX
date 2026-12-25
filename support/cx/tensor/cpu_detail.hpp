// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "tensor.hpp"
#include <cstring>
#include <cmath>
#include <new>
#include <stdexcept>
#include <utility>
namespace cx::tensor::detail {
// Host fmin/fmax may select either representation of equal zeros.
// Preserve the explicit IEEE minimum/maximum signed-zero ordering
// while callers retain their established NaN propagation policy.
inline float ordered_min(float a,float b) noexcept {
    if(a==0.0f && b==0.0f)
        return std::signbit(a)||std::signbit(b)?-0.0f:0.0f;
    return std::fmin(a,b);
}
inline float ordered_max(float a,float b) noexcept {
    if(a==0.0f && b==0.0f)
        return std::signbit(a)&&std::signbit(b)?-0.0f:0.0f;
    return std::fmax(a,b);
}

inline auto fail(ErrorCode code,std::string message){return std::unexpected(Error{code,std::move(message)});}
template<class F> auto guard(F&& action)->decltype(action()){
    try{return action();}catch(const std::bad_alloc&){return fail(ErrorCode::allocation,"CPU tensor allocation failed");}
    catch(const std::length_error&){return fail(ErrorCode::allocation,"CPU tensor allocation exceeds container limits");}
}
inline Result<void> view_status(TensorView input){
    auto bytes=required_bytes(input.layout);if(!bytes)return std::unexpected(bytes.error());
    if(*bytes>input.storage.size())return fail(ErrorCode::bounds,"Tensor layout exceeds borrowed storage");return {};
}
inline Result<void> f32_view(TensorView input){
    if(input.layout.dtype!=DType::f32)return fail(ErrorCode::dtype,"CPU operator requires f32 input");return view_status(input);
}
inline Result<float> linear(TensorView value,std::size_t index){return read_f32(value,index_from_linear(value.layout.shape,index));}
inline Result<void> linear(MutableTensorView value,std::size_t index,float scalar){return write_f32(value,index_from_linear(value.layout.shape,index),scalar);}
inline std::size_t linear_index(const Shape& shape,const Shape& index){
    std::size_t offset=0;for(std::size_t i=0;i<shape.size();++i)offset=offset*shape[i]+index[i];return offset;
}
inline Shape axis_index(const Shape& shape,std::size_t axis,const Shape& outer,std::size_t coordinate){
    Shape result(shape.size());for(std::size_t d=0,j=0;d<shape.size();++d)result[d]=d==axis?coordinate:outer[j++];return result;
}
}
