// SPDX-License-Identifier: Apache-2.0
#include "quantized_matmul.hpp"
#include "cpu_detail.hpp"
#include <cmath>
#include <limits>
namespace cx::tensor {
namespace {
int integer(const QuantizedTensor& tensor,std::size_t index){if(tensor.format==QuantizedFormat::q4_symmetric){const auto nibble=(tensor.bytes[index/2]>>((index%2)*4))&15u;return(nibble&8)?static_cast<int>(nibble)-16:static_cast<int>(nibble);}const auto byte=tensor.bytes[index];return byte>=128?static_cast<int>(byte)-256:byte;}
}
Result<Tensor> quantized_matmul(TensorView a,const QuantizedTensor& b,std::size_t max_bytes){return detail::guard([&]()->Result<Tensor>{
    if(auto status=detail::f32_view(a);!status)return std::unexpected(status.error());if(a.layout.shape.size()!=2||b.shape.size()!=2)return detail::fail(ErrorCode::invalid_shape,"Quantized matmul requires rank-two inputs");if(a.layout.shape[1]!=b.shape[0])return detail::fail(ErrorCode::incompatible_shape,"Quantized matmul inner dimensions differ");if(b.format!=QuantizedFormat::q4_symmetric&&b.format!=QuantizedFormat::q8_symmetric)return detail::fail(ErrorCode::unsupported,"Unknown CX quantized format");auto count=elements(b.shape);if(!count)return std::unexpected(count.error());const std::size_t blocks=*count/32+(*count%32!=0),width=b.format==QuantizedFormat::q4_symmetric?16:32;
    if(blocks>std::numeric_limits<std::size_t>::max()/width||b.bytes.size()!=blocks*width||b.scales.size()!=blocks)return detail::fail(ErrorCode::invalid_data,"Quantized matmul block counts differ from logical shape");for(std::size_t block=0;block<blocks;++block){const auto scale=b.scales[block];if(!std::isfinite(scale)||scale<0)return detail::fail(ErrorCode::invalid_data,"Quantized matmul scale must be finite and nonnegative");for(std::size_t j=0;j<32;++j){const auto index=block*32+j;const auto q=integer(b,index);if((b.format==QuantizedFormat::q4_symmetric&&q==-8)||((index>=*count||scale==0)&&q!=0))return detail::fail(ErrorCode::invalid_data,"Quantized matmul reserved value, padding or zero block is inconsistent");}}
    const Shape shape{a.layout.shape[0],b.shape[1]};auto output=Tensor::allocate(DType::f32,shape,max_bytes);if(!output)return std::unexpected(output.error());auto outputs=elements(shape);if(!outputs)return std::unexpected(outputs.error());for(std::size_t i=0;i<*outputs;++i){const auto row=i/shape[1],column=i%shape[1];double sum=0,correction=0;for(std::size_t inner=0;inner<b.shape[0];++inner){auto value=read_f32(a,Shape{row,inner});if(!value)return std::unexpected(value.error());const auto index=inner*b.shape[1]+column;const float weight=static_cast<float>(integer(b,index))*b.scales[index/32];const double term=static_cast<double>(*value)*weight,next=sum+term;
        if(std::isfinite(sum)&&std::isfinite(term)&&std::isfinite(next))
            correction+=std::abs(sum)>=std::abs(term)?(sum-next)+term:(term-next)+sum;
        else correction=0;
        sum=next;}auto written=write_f32(output->view(),Shape{row,column},static_cast<float>(sum+correction));if(!written)return std::unexpected(written.error());}return std::move(*output);
});}
}
