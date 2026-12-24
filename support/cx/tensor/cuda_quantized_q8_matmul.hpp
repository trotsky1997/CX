// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cuda_buffer.hpp"
#include "cuda_stream.hpp"
#include "ggml_quant.hpp"
namespace cx::tensor {
// F32 input [M,K] times transposed GGML Q8_0 weight rows [N,K].
// The output owns [M,N] on the stream's device after completion.
Result<CudaTensor> cuda_quantized_q8_matmul(TensorView input,Shape weight_shape,
    std::span<const std::uint8_t> bytes,int device,CudaStream& stream,std::size_t max_bytes=default_max_bytes);
}
