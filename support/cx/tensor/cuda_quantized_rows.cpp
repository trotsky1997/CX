// SPDX-License-Identifier: Apache-2.0
#include "cuda_quantized_q4_matmul.hpp"
#include "cuda_device_access.hpp"
#include "cpu_detail.hpp"
#include <array>
#include <limits>
extern "C" int cx_tensor_cuda_quantized_rows_raw(const float*,const std::uint8_t*,float*,
    std::size_t,std::size_t,std::size_t,bool,int,void*,char*,std::size_t);
namespace cx::tensor {
namespace {
Result<CudaTensor> rows(TensorView input,Shape weight_shape,std::span<const std::uint8_t> bytes,
                        int device,CudaStream& stream,std::size_t max_bytes,bool q4){
    if(input.dtype()!=DType::f32||input.shape().size()!=2||weight_shape.size()!=2||
       !weight_shape[1]||weight_shape[1]%32||input.shape()[1]!=weight_shape[1])
        return detail::fail(ErrorCode::incompatible_shape,"Expected F32 input[M,K], GGML rows[N,K], and K divisible by 32");
    if(!stream.valid()||stream.device()!=device)return detail::fail(ErrorCode::device,"CUDA stream device differs");
    const auto m=input.shape()[0],k=input.shape()[1],n=weight_shape[0];
    const std::size_t block_bytes=q4?18u:34u;
    if(n&&k/32>std::numeric_limits<std::size_t>::max()/n/block_bytes)
        return detail::fail(ErrorCode::overflow,"Quantized weight byte count overflows");
    if(bytes.size()!=n*(k/32)*block_bytes||bytes.size()>max_bytes)
        return detail::fail(ErrorCode::invalid_data,"Quantized weight payload length or budget differs");
    for(std::size_t off=0;off<bytes.size();off+=block_bytes)
        if ((bytes[off+1]&0x7c)==0x7c)
            return detail::fail(ErrorCode::invalid_data,"GGML row scale must be finite");
    auto a=CudaTensor::from_view(input,device,max_bytes);
    auto w=CudaBuffer::allocate(bytes.size(),device,max_bytes);
    auto out=CudaTensor::allocate(DType::f32,{m,n},device,max_bytes);
    if(!a)return std::unexpected(a.error());
    if(!w)return std::unexpected(w.error());
    if(!out)return std::unexpected(out.error());
    auto uploaded=w->upload(std::as_bytes(bytes));if(!uploaded)return std::unexpected(uploaded.error());
    if(!m||!n)return std::move(*out);
    char message[256]={};
    if(cx_tensor_cuda_quantized_rows_raw(static_cast<const float*>(CudaDeviceAccess::data(std::as_const(*a))),
        static_cast<const std::uint8_t*>(w->data()),static_cast<float*>(CudaDeviceAccess::data(*out)),
        m,k,n,q4,device,CudaDeviceAccess::stream(stream),message,sizeof(message)))
        return detail::fail(ErrorCode::device,message);
    return std::move(*out);
}
}
Result<CudaTensor> cuda_quantized_q8_matmul(TensorView input,Shape weight_shape,
    std::span<const std::uint8_t> bytes,int device,CudaStream& stream,std::size_t max_bytes){
    return rows(input,std::move(weight_shape),bytes,device,stream,max_bytes,false);
}
Result<CudaTensor> cuda_quantized_q4_matmul(TensorView input,Shape weight_shape,
    std::span<const std::uint8_t> bytes,int device,CudaStream& stream,std::size_t max_bytes){
    return rows(input,std::move(weight_shape),bytes,device,stream,max_bytes,true);
}
}
