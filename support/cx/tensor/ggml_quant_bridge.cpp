#include "ggml_quant_bridge.hpp"
#include "matmul.hpp"
#include "cpu_detail.hpp"
#include <array>
#include <cstring>
#include <memory>
#ifndef CX_TENSOR_GGML_BACKEND_ENABLED
#define CX_TENSOR_GGML_BACKEND_ENABLED 0
#endif
#if CX_TENSOR_GGML_BACKEND_ENABLED
#include <ggml.h>
#include <ggml-cpu.h>
#include <ggml-backend.h>
#endif
namespace cx::tensor {
Result<Tensor> ggml_quantized_rows_matmul(TensorView input,const QuantizedRows& weights,
    GgmlRowFormat format,GgmlGraphOptions options,std::size_t max_bytes){
    if(input.dtype()!=DType::f32||input.shape().size()!=2||weights.shape.size()!=2||
       input.shape()[1]!=weights.shape[1]||!weights.shape[1]||weights.shape[1]%32||
       options.threads<1||options.threads>256)
        return detail::fail(ErrorCode::invalid_shape,"Invalid ggml quantized matmul shape or threads");
    if(format!=GgmlRowFormat::q4_0&&format!=GgmlRowFormat::q8_0)
        return detail::fail(ErrorCode::invalid_data,"Unknown ggml quantized row format");
    if(auto status=detail::view_status(input);!status)
        return std::unexpected(status.error());
    const auto m=input.shape()[0],k=input.shape()[1],n=weights.shape[0];
    const auto count=elements(weights.shape);if(!count)return std::unexpected(count.error());
    const std::size_t block=format==GgmlRowFormat::q4_0?18:34;
    if(*count/32>max_bytes/block||weights.bytes.size()!=*count/32*block)
        return detail::fail(ErrorCode::invalid_data,"Invalid ggml quantized row byte count");
    // Packed GGML blocks begin with a little-endian binary16 scale.
    for (std::size_t off=0;off<weights.bytes.size();off+=block)
        if ((weights.bytes[off+1]&0x7c)==0x7c)
            return detail::fail(ErrorCode::invalid_data,"GGML row scale must be finite");
    auto fallback=[&]()->Result<Tensor>{
        if(options.fallback!=GgmlFallback::cpu)return detail::fail(ErrorCode::unsupported,"ggml quantized backend unavailable");
        // A validated empty output does not need a decoded weight tensor.
        // Keep the same owning shape and byte-budget semantics as the
        // enabled backend's empty-output path.
        if(!m||!n)return Tensor::allocate(DType::f32,{m,n},max_bytes);
        auto decoded=format==GgmlRowFormat::q4_0?dequantize_q4_0(weights.shape,weights.bytes,max_bytes):
            dequantize_q8_0(weights.shape,weights.bytes,max_bytes);
        if(!decoded)return std::unexpected(decoded.error());
        auto layout=transpose(decoded->layout(),std::array<std::size_t,2>{1,0});
        if(!layout)return std::unexpected(layout.error());
        const TensorView transposed{*layout,decoded->view().storage};
        return matmul(input,transposed,max_bytes);
    };
#if !CX_TENSOR_GGML_BACKEND_ENABLED
    return fallback();
#else
    if(!m||!n)return Tensor::allocate(DType::f32,{m,n},max_bytes);
    if(options.backend)return fallback(); // This entry uses a CPU context's owned storage.
    auto in=pack(input,max_bytes);if(!in)return std::unexpected(in.error());
    auto out=Tensor::allocate(DType::f32,{m,n},max_bytes);if(!out)return out;
    auto remaining=max_bytes;
    auto take=[&](std::size_t bytes){if(bytes>remaining)return false;remaining-=bytes;return true;};
    const auto overhead=ggml_graph_overhead()+3*ggml_tensor_overhead()+4096;
    if(!take(overhead)||!take(weights.bytes.size())||!take(in->view().storage.size())||
       !take(out->view().storage.size()))return detail::fail(ErrorCode::allocation,"ggml context exceeds budget");
    ggml_init_params params{};params.mem_size=max_bytes-remaining;
    if (!take(in->view().storage.size()) || !take(out->view().storage.size()))
        return detail::fail(ErrorCode::allocation,"ggml host tensors exceed budget");
    auto deleter=[](ggml_context* ctx){if(ctx)ggml_free(ctx);};
    std::unique_ptr<ggml_context,decltype(deleter)> ctx(ggml_init(params),deleter);
    if(!ctx)return detail::fail(ErrorCode::allocation,"ggml context unavailable");
    auto* w=ggml_new_tensor_2d(ctx.get(),format==GgmlRowFormat::q4_0?GGML_TYPE_Q4_0:GGML_TYPE_Q8_0,k,n);
    auto* x=ggml_new_tensor_2d(ctx.get(),GGML_TYPE_F32,k,m);
    if(!w||!x)return detail::fail(ErrorCode::allocation,"ggml quantized tensors unavailable");
    std::memcpy(w->data,weights.bytes.data(),weights.bytes.size());
    std::memcpy(x->data,in->view().storage.data(),in->view().storage.size());
    auto* y=ggml_mul_mat(ctx.get(),w,x);auto* graph=ggml_new_graph(ctx.get());
    ggml_build_forward_expand(graph,y);
    auto plan=ggml_graph_plan(graph,options.threads,nullptr);
    if(!take(plan.work_size))return detail::fail(ErrorCode::allocation,"ggml CPU workspace exceeds budget");
    return detail::guard([&]() -> Result<Tensor> {
        std::vector<std::uint8_t> scratch(plan.work_size);
        plan.work_data=scratch.data();
        if(ggml_graph_compute(graph,&plan)!=GGML_STATUS_SUCCESS)return fallback();
        std::memcpy(out->view().storage.data(),y->data,out->view().storage.size());
        return std::move(*out);
    });
#endif
}
}
