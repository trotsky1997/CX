#include "cuda_scatter_add.hpp"
#include "cpu_detail.hpp"
namespace cx::tensor {
Result<Tensor> cuda_scatter_add(TensorView base,TensorView updates,std::span<const std::int64_t> indices,
    std::size_t axis,bool full,bool include_base){
    if(base.dtype()!=DType::f32||updates.dtype()!=DType::f32)
        return detail::fail(ErrorCode::dtype,"CUDA scatter add requires F32");
    if(base.shape().size()!=updates.shape().size())return detail::fail(ErrorCode::invalid_shape,"Scatter rank differs");
    auto b=pack(base),u=pack(updates);auto out=Tensor::allocate(DType::f32,base.shape());
    if(!b)return std::unexpected(b.error());if(!u)return std::unexpected(u.error());if(!out)return std::unexpected(out.error());
    auto nb=elements(base.shape()),nu=elements(updates.shape());if(!nb)return std::unexpected(nb.error());if(!nu)return std::unexpected(nu.error());
    auto bv=b->view(),uv=u->view(),ov=out->view();char message[256]={};
    if(cuda_scatter_add_f32(reinterpret_cast<const float*>(bv.storage.data()),*nb,
        reinterpret_cast<const float*>(uv.storage.data()),*nu,indices.data(),indices.size(),
        base.shape().data(),updates.shape().data(),base.shape().size(),axis,full,include_base,
        reinterpret_cast<float*>(ov.storage.data()),*nb,message,sizeof(message)))
        return detail::fail(ErrorCode::device,message);
    return std::move(*out);
}
}
