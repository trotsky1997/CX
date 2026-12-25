// SPDX-License-Identifier: Apache-2.0
#include "quantize.hpp"
#include "cpu_detail.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
namespace cx::tensor {
Result<QuantizedTensor> quantize(TensorView input,QuantizedFormat format){return detail::guard([&]()->Result<QuantizedTensor>{
    if(format!=QuantizedFormat::q4_symmetric&&format!=QuantizedFormat::q8_symmetric)return detail::fail(ErrorCode::unsupported,"Unknown quantized format");
    if(auto r=detail::f32_view(input);!r)return std::unexpected(r.error());auto count=elements(input.layout.shape);if(!count)return std::unexpected(count.error());
    const std::size_t blocks=*count/32+(*count%32!=0),width=format==QuantizedFormat::q4_symmetric?16u:32u;
    if(blocks>default_max_bytes/width||blocks>default_max_bytes/sizeof(float))return detail::fail(ErrorCode::allocation,"Quantized tensor exceeds byte budget");
    QuantizedTensor output{input.layout.shape,format,std::vector<float>(blocks),std::vector<std::uint8_t>(blocks*width,0)};
    const auto range=format==QuantizedFormat::q4_symmetric?7:127;
    for(std::size_t block=0;block<blocks;++block){float values[32]{};float largest=0;
        for(std::size_t j=0;j<32&&block*32+j<*count;++j){auto value=detail::linear(input,block*32+j);if(!value)return std::unexpected(value.error());if(!std::isfinite(*value))return detail::fail(ErrorCode::invalid_data,"Quantization requires finite inputs");values[j]=*value;largest=std::max(largest,std::abs(*value));}
        float scale=largest/static_cast<float>(range);if(largest!=0&&scale==0)scale=largest;
        // Rounded F32 scale can overflow when reconstructed at the largest code.
        // Only move down when the actual endpoint would be nonfinite.
        if (!std::isfinite(scale*static_cast<float>(range)))
            scale=std::nextafter(scale,0.0f);
        output.scales[block]=scale;
        for(std::size_t j=0;j<32;++j){const int q=scale==0?0:std::clamp(static_cast<int>(std::round(static_cast<double>(values[j])/scale)),-range,range);
            if(format==QuantizedFormat::q4_symmetric)output.bytes[block*16+j/2]|=static_cast<std::uint8_t>((static_cast<unsigned>(q)&15u)<<((j%2)*4));
            else output.bytes[block*32+j]=static_cast<std::uint8_t>(q);}}
    return output;
});}
Result<Tensor> dequantize(const QuantizedTensor& input){return detail::guard([&]()->Result<Tensor>{
    if(input.format!=QuantizedFormat::q4_symmetric&&input.format!=QuantizedFormat::q8_symmetric)return detail::fail(ErrorCode::unsupported,"Unknown quantized format");
    auto count=elements(input.shape);if(!count)return std::unexpected(count.error());const std::size_t blocks=*count/32+(*count%32!=0),width=input.format==QuantizedFormat::q4_symmetric?16u:32u;
    if(blocks>default_max_bytes/width||input.scales.size()!=blocks||input.bytes.size()!=blocks*width)return detail::fail(ErrorCode::invalid_data,"Quantized shape, block scales and byte payload differ");
    auto output=Tensor::allocate(DType::f32,input.shape);if(!output)return std::unexpected(output.error());auto destination=output->view();
    for(std::size_t block=0;block<blocks;++block){const auto scale=input.scales[block];if(!std::isfinite(scale)||scale<0)return detail::fail(ErrorCode::invalid_data,"Quantized scale must be finite and nonnegative");
        for(std::size_t j=0;j<32;++j){int q;
            if(input.format==QuantizedFormat::q4_symmetric){const auto raw=(input.bytes[block*16+j/2]>>((j%2)*4))&15u;q=(raw&8)?static_cast<int>(raw)-16:static_cast<int>(raw);if(q==-8)return detail::fail(ErrorCode::invalid_data,"Q4 reserved nibble is not a value");}
            else{const auto raw=input.bytes[block*32+j];q=raw>=128?static_cast<int>(raw)-256:raw;}
            const auto index=block*32+j;if((index>=*count||scale==0)&&q!=0)return detail::fail(ErrorCode::invalid_data,"Quantized padding or zero block contains nonzero values");
            if(index<*count){auto result=detail::linear(destination,index,static_cast<float>(q)*scale);if(!result)return std::unexpected(result.error());}}}
    return std::move(*output);
});}
}
