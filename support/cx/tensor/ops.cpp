// SPDX-License-Identifier: Apache-2.0
#include "ops.hpp"
#include "cpu_detail.hpp"
#include <cmath>
#include <limits>
namespace cx::tensor {
namespace {
float apply(BinaryOp op,float a,float b){
    if((op==BinaryOp::minimum||op==BinaryOp::maximum)&&(std::isnan(a)||std::isnan(b)))return std::numeric_limits<float>::quiet_NaN();
    switch(op){case BinaryOp::add:return a+b;case BinaryOp::sub:return a-b;case BinaryOp::mul:return a*b;case BinaryOp::div:return a/b;case BinaryOp::minimum:return detail::ordered_min(a,b);case BinaryOp::maximum:return detail::ordered_max(a,b);}return 0;
}
float apply(UnaryOp op,float value){switch(op){case UnaryOp::neg:return -value;case UnaryOp::relu:return std::isnan(value)?value:std::fmax(0.0f,value);case UnaryOp::exp:return std::exp(value);case UnaryOp::log:return std::log(value);case UnaryOp::sqrt:return std::sqrt(value);case UnaryOp::abs:return std::abs(value);case UnaryOp::log1p:return std::log1p(value);case UnaryOp::expm1:return std::expm1(value);}return 0;}
}
Result<Tensor> binary(BinaryOp op,TensorView lhs,TensorView rhs){return detail::guard([&]()->Result<Tensor>{
    if(static_cast<unsigned>(op)>static_cast<unsigned>(BinaryOp::maximum))return detail::fail(ErrorCode::unsupported,"Unknown binary operator");
    if(auto r=detail::f32_view(lhs);!r)return std::unexpected(r.error());if(auto r=detail::f32_view(rhs);!r)return std::unexpected(r.error());
    auto shape=broadcast_shape(lhs.layout.shape,rhs.layout.shape);if(!shape)return std::unexpected(shape.error());
    auto output=Tensor::allocate(DType::f32,*shape);if(!output)return std::unexpected(output.error());auto count=elements(*shape);if(!count)return std::unexpected(count.error());
    auto destination=output->view();for(std::size_t i=0;i<*count;++i){auto index=index_from_linear(*shape,i);
        auto a=read_f32(lhs,broadcast_index(index,lhs.layout.shape));if(!a)return std::unexpected(a.error());
        auto b=read_f32(rhs,broadcast_index(index,rhs.layout.shape));if(!b)return std::unexpected(b.error());
        auto written=write_f32(destination,index,apply(op,*a,*b));if(!written)return std::unexpected(written.error());}
    return std::move(*output);
});}
Result<Tensor> unary(UnaryOp op,TensorView input){return detail::guard([&]()->Result<Tensor>{
    if(static_cast<unsigned>(op)>static_cast<unsigned>(UnaryOp::expm1))return detail::fail(ErrorCode::unsupported,"Unknown unary operator");
    if(auto r=detail::f32_view(input);!r)return std::unexpected(r.error());auto output=Tensor::allocate(DType::f32,input.layout.shape);if(!output)return std::unexpected(output.error());
    auto count=elements(input.layout.shape);if(!count)return std::unexpected(count.error());auto destination=output->view();
    for(std::size_t i=0;i<*count;++i){auto index=index_from_linear(input.layout.shape,i);auto value=read_f32(input,index);if(!value)return std::unexpected(value.error());auto result=write_f32(destination,index,apply(op,*value));if(!result)return std::unexpected(result.error());}
    return std::move(*output);
});}
Result<Tensor> clamp(TensorView input,float minimum,float maximum){return detail::guard([&]()->Result<Tensor>{
    if(!std::isfinite(minimum)||!std::isfinite(maximum)||minimum>maximum)
        return detail::fail(ErrorCode::invalid_data,"Clamp bounds must be finite and ordered");
    if(auto r=detail::f32_view(input);!r)return std::unexpected(r.error());
    auto output=Tensor::allocate(DType::f32,input.layout.shape);if(!output)return std::unexpected(output.error());
    auto count=elements(input.layout.shape);if(!count)return std::unexpected(count.error());
    auto destination=output->view();
    for(std::size_t k=0;k<*count;++k){
        auto x=detail::linear(input,k);if(!x)return std::unexpected(x.error());
        const float y=std::isnan(*x)?*x:*x<minimum?minimum:*x>maximum?maximum:*x;
        auto w=detail::linear(destination,k,y);if(!w)return std::unexpected(w.error());
    }
    return std::move(*output);
});}
Result<Tensor> full(Shape shape,float value){return detail::guard([&]()->Result<Tensor>{
    auto output=Tensor::allocate(DType::f32,std::move(shape));if(!output)return std::unexpected(output.error());auto count=elements(output->shape());if(!count)return std::unexpected(count.error());auto view=output->view();
    for(std::size_t i=0;i<*count;++i){auto result=detail::linear(view,i,value);if(!result)return std::unexpected(result.error());}return std::move(*output);
});}
Result<Tensor> scale(TensorView input,float factor){auto scalar=full({},factor);if(!scalar)return std::unexpected(scalar.error());return binary(BinaryOp::mul,input,scalar->view());}
}
