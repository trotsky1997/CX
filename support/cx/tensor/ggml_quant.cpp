// SPDX-License-Identifier: Apache-2.0
#include "ggml_quant.hpp"
#include "cpu_detail.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
namespace cx::tensor {
namespace {
void put_half(std::uint8_t* output,std::uint16_t value){output[0]=static_cast<std::uint8_t>(value);output[1]=static_cast<std::uint8_t>(value>>8);}
std::uint16_t get_half(const std::uint8_t* input){return static_cast<std::uint16_t>(static_cast<unsigned>(input[0])|(static_cast<unsigned>(input[1])<<8));}
Result<std::size_t> row_count(const Shape& shape){if(shape.empty()||!shape.back()||shape.back()%32)return detail::fail(ErrorCode::invalid_shape,"GGML quantized row width must be a positive multiple of 32");return elements(shape);}
Result<QuantizedRows> encode(TensorView source,bool q4,std::size_t max_bytes){return detail::guard([&]()->Result<QuantizedRows>{
    if(auto status=detail::f32_view(source);!status)return std::unexpected(status.error());auto count=row_count(source.layout.shape);if(!count)return std::unexpected(count.error());const std::size_t width=q4?18:34,blocks=*count/32;if(blocks>max_bytes/width)return detail::fail(ErrorCode::allocation,"GGML encoded rows exceed their byte budget");QuantizedRows output{source.layout.shape,std::vector<std::uint8_t>(blocks*width)};
    for(std::size_t block=0;block<blocks;++block){float values[32];float largest=0,signed_largest=0;for(std::size_t j=0;j<32;++j){auto value=detail::linear(source,block*32+j);if(!value)return std::unexpected(value.error());if(!std::isfinite(*value))return detail::fail(ErrorCode::invalid_data,"GGML quantization requires finite input");values[j]=*value;if(std::abs(*value)>largest){largest=std::abs(*value);signed_largest=*value;}}
        const float delta=q4?signed_largest/-8.0f:largest/127.0f;auto encoded=float_to_half_bits(delta);const auto stored_delta=half_bits_to_float(encoded);if(!std::isfinite(stored_delta))return detail::fail(ErrorCode::invalid_data,"GGML scale does not fit finite binary16");if(largest!=0.0f&&stored_delta==0.0f)return detail::fail(ErrorCode::invalid_data,"GGML nonzero row scale underflows binary16");auto bytes=output.bytes.data()+block*width;put_half(bytes,encoded);
        if(q4){for(std::size_t j=0;j<16;++j){auto quant=[&](float value){const auto raw=delta==0?8.5:static_cast<double>(value)/delta+8.5;return static_cast<unsigned>(std::clamp(raw,0.0,15.0));};bytes[2+j]=static_cast<std::uint8_t>(quant(values[j])|(quant(values[j+16])<<4));}}
        else for(std::size_t j=0;j<32;++j){const auto raw=delta==0?0.0:std::round(static_cast<double>(values[j])/delta);const auto value=static_cast<int>(std::clamp(raw,-127.0,127.0));bytes[2+j]=static_cast<std::uint8_t>(value);}}
    return output;
});}
Result<Tensor> decode(Shape shape,std::span<const std::uint8_t> bytes,bool q4,std::size_t max_bytes){return detail::guard([&]()->Result<Tensor>{
    auto count=row_count(shape);if(!count)return std::unexpected(count.error());const std::size_t width=q4?18:34,blocks=*count/32;if(blocks>std::numeric_limits<std::size_t>::max()/width||bytes.size()!=blocks*width)return detail::fail(ErrorCode::invalid_data,"GGML row payload length differs from shape");auto output=Tensor::allocate(DType::f32,std::move(shape),max_bytes);if(!output)return std::unexpected(output.error());
    for(std::size_t block=0;block<blocks;++block){const auto* source=bytes.data()+block*width;const auto delta=half_bits_to_float(get_half(source));if(!std::isfinite(delta))return detail::fail(ErrorCode::invalid_data,"GGML row scale must be finite");for(std::size_t j=0;j<32;++j){int value;if(q4){const auto packed=source[2+j%16];value=static_cast<int>((packed>>(j<16?0:4))&15u)-8;}else{const auto raw=source[2+j];value=raw>=128?static_cast<int>(raw)-256:raw;}auto written=detail::linear(output->view(),block*32+j,value*delta);if(!written)return std::unexpected(written.error());}}return std::move(*output);
});}
}
Result<QuantizedRows> quantize_q4_0(TensorView source,std::size_t max_bytes){return encode(source,true,max_bytes);}
Result<QuantizedRows> quantize_q8_0(TensorView source,std::size_t max_bytes){return encode(source,false,max_bytes);}
Result<Tensor> dequantize_q4_0(Shape shape,std::span<const std::uint8_t> bytes,std::size_t max_bytes){return decode(std::move(shape),bytes,true,max_bytes);}
Result<Tensor> dequantize_q8_0(Shape shape,std::span<const std::uint8_t> bytes,std::size_t max_bytes){return decode(std::move(shape),bytes,false,max_bytes);}
}
