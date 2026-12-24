#pragma once
#include "cuda_quantized_q8_matmul.hpp"
namespace cx::tensor {
// Identical row-wise semantics using GGML Q4_0.
Result<CudaTensor> cuda_quantized_q4_matmul(TensorView input,Shape weight_shape,
    std::span<const std::uint8_t> bytes,int device,CudaStream& stream,std::size_t max_bytes=default_max_bytes);
}
