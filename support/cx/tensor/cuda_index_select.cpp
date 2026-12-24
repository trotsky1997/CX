#include "cuda_index_select.hpp"
#include "cuda_device_access.hpp"
#include "cpu_detail.hpp"
extern "C" int cx_tensor_cuda_index_select_raw(const float*,float*,std::size_t,std::size_t,
    const std::int64_t*,std::size_t,std::size_t,int,char*,std::size_t);
namespace cx::tensor {
Result<CudaTensor> cuda_index_select(const CudaTensor& input,std::size_t axis,
    std::span<const std::int64_t> indices,std::size_t max_bytes){
    if(!input.valid()||input.dtype()!=DType::f32)return detail::fail(ErrorCode::dtype,"Expected CUDA F32 tensor");
    if(axis>=input.shape().size())return detail::fail(ErrorCode::invalid_axis,"Index selection axis exceeds rank");
    for(auto ix:indices)if(ix<0||static_cast<std::uint64_t>(ix)>=input.shape()[axis])
        return detail::fail(ErrorCode::index,"Index exceeds selected axis");
    Shape shape=input.shape();shape[axis]=indices.size();
    auto count=elements(shape);if(!count)return std::unexpected(count.error());
    auto output=CudaTensor::allocate(DType::f32,shape,input.device(),max_bytes);
    if(!output)return std::unexpected(output.error());
    if(!*count)return std::move(*output);
    Shape inner_shape(shape.begin()+static_cast<std::ptrdiff_t>(axis+1),shape.end());
    auto inner=elements(inner_shape);if(!inner)return std::unexpected(inner.error());
    auto index=CudaBuffer::allocate(indices.size_bytes(),input.device(),max_bytes);
    if(!index)return std::unexpected(index.error());
    auto upload=index->upload(std::as_bytes(indices));if(!upload)return std::unexpected(upload.error());
    char message[256]={};
    if(cx_tensor_cuda_index_select_raw(static_cast<const float*>(CudaDeviceAccess::data(input)),
        static_cast<float*>(CudaDeviceAccess::data(*output)),input.shape()[axis],*inner,
        static_cast<const std::int64_t*>(index->data()),indices.size(),*count,input.device(),message,sizeof(message)))
        return detail::fail(ErrorCode::device,message);
    return std::move(*output);
}
}
