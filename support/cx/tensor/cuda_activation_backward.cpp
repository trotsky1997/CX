// SPDX-License-Identifier: Apache-2.0
#include "cuda_activation_backward.hpp"
#include "cuda_device_access.hpp"
#include <array>

extern "C" int cx_tensor_cuda_activation_backward_device_raw(
    const void*,const void*,void*,std::size_t,int,int,void*,char*,std::size_t);

namespace cx::tensor {
Result<CudaTensor> cuda_activation_backward(const CudaTensor& input,const CudaTensor& upstream,
    CudaActivationOp operation,CudaStream& stream,std::size_t max_bytes) {
    if(!input.valid()||!upstream.valid()||!stream.valid()||
       input.device()!=upstream.device()||input.device()!=stream.device())
        return std::unexpected(Error{ErrorCode::device,"Invalid CUDA activation tensor or stream"});
    if(input.dtype()!=DType::f32||upstream.dtype()!=DType::f32)
        return std::unexpected(Error{ErrorCode::dtype,"CUDA activation backward expects F32"});
    if(input.shape()!=upstream.shape())
        return std::unexpected(Error{ErrorCode::invalid_shape,"CUDA activation backward shape mismatch"});
    switch(operation) {
    case CudaActivationOp::relu: case CudaActivationOp::sigmoid: case CudaActivationOp::tanh:
    case CudaActivationOp::silu: case CudaActivationOp::gelu: break;
    default: return std::unexpected(Error{ErrorCode::unsupported,"Unknown CUDA activation"});
    }
    auto count=elements(input.shape());
    if(!count)return std::unexpected(count.error());
    auto output=CudaTensor::allocate(DType::f32,input.shape(),input.device(),max_bytes);
    if(!output)return output;
    std::array<char,512> message{};
    if(cx_tensor_cuda_activation_backward_device_raw(CudaDeviceAccess::data(input),CudaDeviceAccess::data(upstream),
        CudaDeviceAccess::data(*output),*count,static_cast<int>(operation),input.device(),CudaDeviceAccess::stream(stream),
        message.data(),message.size()))
        return std::unexpected(Error{ErrorCode::device,message.data()});
    return output;
}
} // namespace cx::tensor
