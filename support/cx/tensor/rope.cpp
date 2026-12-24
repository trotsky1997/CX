// SPDX-License-Identifier: Apache-2.0
#include "rope.hpp"
#include "cpu_detail.hpp"
#include <cmath>
#include <limits>
namespace cx::tensor {
Result<Tensor> rope(TensorView input,std::size_t rotary_dimension,std::size_t position_offset,double theta){return detail::guard([&]()->Result<Tensor>{
    if(auto status=detail::f32_view(input);!status)return std::unexpected(status.error());const auto& shape=input.layout.shape;if(shape.size()!=2&&shape.size()!=3)return detail::fail(ErrorCode::invalid_shape,"RoPE input rank must be two or three");
    if(rotary_dimension%2||rotary_dimension>shape.back())return detail::fail(ErrorCode::invalid_shape,"RoPE rotary width must be even and within features");if(!std::isfinite(theta)||theta<=0)return detail::fail(ErrorCode::invalid_data,"RoPE theta must be finite and positive");
    const auto sequence=shape[shape.size()-2],batches=shape.size()==3?shape[0]:std::size_t(1);if(sequence&&position_offset>std::numeric_limits<std::size_t>::max()-(sequence-1))return detail::fail(ErrorCode::overflow,"RoPE absolute position overflows");
    auto output=pack(input);if(!output)return std::unexpected(output.error());auto destination=output->view();auto index=[&](std::size_t b,std::size_t row,std::size_t feature){return shape.size()==3?Shape{b,row,feature}:Shape{row,feature};};
    for(std::size_t b=0;b<batches;++b)for(std::size_t row=0;row<sequence;++row)for(std::size_t pair=0;pair<rotary_dimension/2;++pair){const auto angle=static_cast<double>(position_offset+row)/std::pow(theta,(2.0*pair)/rotary_dimension);if(!std::isfinite(angle))return detail::fail(ErrorCode::overflow,"RoPE phase cannot be represented");const auto cosine=std::cos(angle),sine=std::sin(angle);auto even=index(b,row,2*pair),odd=index(b,row,2*pair+1);auto x=read_f32(input,even),y=read_f32(input,odd);if(!x)return std::unexpected(x.error());if(!y)return std::unexpected(y.error());auto a=write_f32(destination,even,static_cast<float>(*x*cosine-*y*sine));if(!a)return std::unexpected(a.error());auto c=write_f32(destination,odd,static_cast<float>(*x*sine+*y*cosine));if(!c)return std::unexpected(c.error());}
    return std::move(*output);
});}
}
