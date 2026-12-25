// SPDX-License-Identifier: Apache-2.0
#include "rope.hpp"
#include "cpu_detail.hpp"
#include <cmath>
#include <algorithm>
#include <limits>
namespace cx::tensor {
Result<void> validate_rope_shape(const Shape& shape,std::size_t rotary_dimension,
                                 std::size_t position_offset,double theta) {
    if(shape.size()!=2&&shape.size()!=3)return detail::fail(ErrorCode::invalid_shape,"RoPE input rank must be two or three");
    if(rotary_dimension%2||rotary_dimension>shape.back())return detail::fail(ErrorCode::invalid_shape,"RoPE rotary width must be even and within features");
    if(!std::isfinite(theta)||theta<=0)return detail::fail(ErrorCode::invalid_data,"RoPE theta must be finite and positive");
    const auto sequence=shape[shape.size()-2];
    if(sequence&&position_offset>std::numeric_limits<std::size_t>::max()-(sequence-1))return detail::fail(ErrorCode::overflow,"RoPE absolute position overflows");
    return {};
}
namespace {
Result<Tensor> rotate(TensorView input,std::size_t rotary_dimension,std::size_t position_offset,double theta,bool inverse){return detail::guard([&]()->Result<Tensor>{
    if(auto status=detail::f32_view(input);!status)return std::unexpected(status.error());
    const auto& shape=input.layout.shape;
    if(auto status=validate_rope_shape(shape,rotary_dimension,position_offset,theta);!status)return std::unexpected(status.error());
    const auto sequence=shape[shape.size()-2],batches=shape.size()==3?shape[0]:std::size_t(1);
    // Preserve the discrete absolute index through phase construction.
    // Some platforms implement long double as binary64: reject a position
    // beyond its consecutive-integer range rather than silently alias rows.
    constexpr int size_bits=std::numeric_limits<std::size_t>::digits;
    constexpr int phase_bits=std::numeric_limits<long double>::digits;
    if constexpr(phase_bits<size_bits) {
        constexpr auto last_exact=(std::numeric_limits<std::size_t>::max() >>
            (size_bits-std::min(size_bits,phase_bits)))+std::size_t{1};
        if(rotary_dimension&&sequence&&batches&&position_offset+(sequence-1)>last_exact)
            return detail::fail(ErrorCode::overflow,"RoPE position cannot be represented exactly by CPU phase precision");
    }
    auto output=pack(input);if(!output)return std::unexpected(output.error());auto destination=output->view();auto index=[&](std::size_t b,std::size_t row,std::size_t feature){return shape.size()==3?Shape{b,row,feature}:Shape{row,feature};};
    for(std::size_t b=0;b<batches;++b)for(std::size_t row=0;row<sequence;++row)for(std::size_t pair=0;pair<rotary_dimension/2;++pair){const auto angle=static_cast<long double>(position_offset+row)/std::pow(static_cast<long double>(theta),(2.0L*pair)/rotary_dimension);if(!std::isfinite(angle))return detail::fail(ErrorCode::overflow,"RoPE phase cannot be represented");const auto cosine=std::cos(angle),sine=std::sin(inverse ? -angle : angle);auto even=index(b,row,2*pair),odd=index(b,row,2*pair+1);auto x=read_f32(input,even),y=read_f32(input,odd);if(!x)return std::unexpected(x.error());if(!y)return std::unexpected(y.error());auto a=write_f32(destination,even,static_cast<float>(*x*cosine-*y*sine));if(!a)return std::unexpected(a.error());auto c=write_f32(destination,odd,static_cast<float>(*x*sine+*y*cosine));if(!c)return std::unexpected(c.error());}
    return std::move(*output);
});}
} // namespace
Result<Tensor> rope(TensorView input,std::size_t rotary_dimension,std::size_t position_offset,double theta){
    return rotate(input,rotary_dimension,position_offset,theta,false);
}
Result<Tensor> rope_backward(TensorView output_gradient,std::size_t rotary_dimension,std::size_t position_offset,double theta){
    return rotate(output_gradient,rotary_dimension,position_offset,theta,true);
}
}
