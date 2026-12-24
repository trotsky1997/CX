// SPDX-License-Identifier: Apache-2.0
#include "nn.hpp"
#include "cpu_detail.hpp"
#include <cmath>
#include <limits>
namespace cx::tensor {
namespace {
Result<Tensor> normalize(TensorView input,std::size_t axis,float epsilon,bool centered){return detail::guard([&]()->Result<Tensor>{
    if(auto r=detail::f32_view(input);!r)return std::unexpected(r.error());const auto& shape=input.layout.shape;
    if(axis>=shape.size())return detail::fail(ErrorCode::invalid_axis,"Normalization axis is outside rank");
    if(!std::isfinite(epsilon)||epsilon<0)return detail::fail(ErrorCode::invalid_data,"Normalization epsilon must be finite and nonnegative");
    auto output=Tensor::allocate(DType::f32,shape);if(!output)return std::unexpected(output.error());const auto width=shape[axis];if(!width)return std::move(*output);
    Shape outer=shape;outer.erase(outer.begin()+axis);auto count=elements(outer);if(!count)return std::unexpected(count.error());auto destination=output->view();
    for(std::size_t i=0;i<*count;++i){auto base=index_from_linear(outer,i);double mean=0,m2=0,squares=0;
        for(std::size_t k=0;k<width;++k){auto value=read_f32(input,detail::axis_index(shape,axis,base,k));if(!value)return std::unexpected(value.error());const double x=*value;const auto delta=x-mean;mean+=delta/static_cast<double>(k+1);m2+=delta*(x-mean);squares+=x*x;}
        const auto variance=(centered?m2:squares)/static_cast<double>(width);const auto denominator=std::sqrt(variance+epsilon);
        for(std::size_t k=0;k<width;++k){auto index=detail::axis_index(shape,axis,base,k);auto value=read_f32(input,index);if(!value)return std::unexpected(value.error());auto result=write_f32(destination,index,static_cast<float>((*value-(centered?mean:0.0))/denominator));if(!result)return std::unexpected(result.error());}}
    return std::move(*output);
});}
}
Result<Tensor> softmax(TensorView input,std::size_t axis){return detail::guard([&]()->Result<Tensor>{
    if(auto r=detail::f32_view(input);!r)return std::unexpected(r.error());const auto& shape=input.layout.shape;
    if(axis>=shape.size())return detail::fail(ErrorCode::invalid_axis,"Softmax axis is outside rank");auto output=Tensor::allocate(DType::f32,shape);if(!output)return std::unexpected(output.error());const auto width=shape[axis];if(!width)return std::move(*output);
    Shape outer=shape;outer.erase(outer.begin()+axis);auto count=elements(outer);if(!count)return std::unexpected(count.error());auto destination=output->view();
    for(std::size_t i=0;i<*count;++i){auto base=index_from_linear(outer,i);float maximum=-std::numeric_limits<float>::infinity();bool nan=false;std::size_t positive=0;
        for(std::size_t k=0;k<width;++k){auto value=read_f32(input,detail::axis_index(shape,axis,base,k));if(!value)return std::unexpected(value.error());nan=nan||std::isnan(*value);positive+=*value==std::numeric_limits<float>::infinity();if(*value>maximum)maximum=*value;}
        const bool negative_only=maximum==-std::numeric_limits<float>::infinity();double sum=0;
        if(!nan&&!positive&&!negative_only)for(std::size_t k=0;k<width;++k){auto value=read_f32(input,detail::axis_index(shape,axis,base,k));if(!value)return std::unexpected(value.error());sum+=std::exp(static_cast<double>(*value)-maximum);}
        for(std::size_t k=0;k<width;++k){auto index=detail::axis_index(shape,axis,base,k);auto value=read_f32(input,index);if(!value)return std::unexpected(value.error());
            const float result=nan?std::numeric_limits<float>::quiet_NaN():positive?(*value==std::numeric_limits<float>::infinity()?1.0f/static_cast<float>(positive):0.0f):negative_only?1.0f/static_cast<float>(width):static_cast<float>(std::exp(static_cast<double>(*value)-maximum)/sum);
            auto written=write_f32(destination,index,result);if(!written)return std::unexpected(written.error());}}
    return std::move(*output);
});}
Result<Tensor> layer_norm(TensorView input,std::size_t axis,float epsilon){return normalize(input,axis,epsilon,true);}
Result<Tensor> rms_norm(TensorView input,std::size_t axis,float epsilon){return normalize(input,axis,epsilon,false);}
Result<Tensor> embedding(TensorView table,std::span<const std::size_t> ids){return detail::guard([&]()->Result<Tensor>{
    if(auto r=detail::f32_view(table);!r)return std::unexpected(r.error());if(table.layout.shape.size()!=2)return detail::fail(ErrorCode::invalid_shape,"Embedding table must have rank two");
    for(auto id:ids)if(id>=table.layout.shape[0])return detail::fail(ErrorCode::index,"Embedding ID is outside the vocabulary");
    auto output=Tensor::allocate(DType::f32,{ids.size(),table.layout.shape[1]});if(!output)return std::unexpected(output.error());auto destination=output->view();
    for(std::size_t row=0;row<ids.size();++row)for(std::size_t col=0;col<table.layout.shape[1];++col){const Shape source{ids[row],col},target{row,col};auto value=read_f32(table,source);if(!value)return std::unexpected(value.error());auto written=write_f32(destination,target,*value);if(!written)return std::unexpected(written.error());}return std::move(*output);
});}
}
