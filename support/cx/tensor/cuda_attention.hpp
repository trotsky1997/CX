// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstddef>
#if !defined(__CUDACC__)
#include "attention.hpp"
#include "cuda_buffer.hpp"
#endif

namespace cx::tensor {
struct CudaAttentionShape {
    std::size_t batches, queries, keys, features, outputs;
    std::size_t mask_batch_stride, mask_query_stride, mask_key_stride;
    std::size_t causal_offset;
    bool causal;
};
int cuda_attention_device_f32(const float* query, const float* key, const float* value,
    const float* mask, float* output, CudaAttentionShape shape,
    std::size_t output_count, int device, char* message, std::size_t capacity);

#if !defined(__CUDACC__)
// Contiguous resident F32 tensors, using the CPU attention shape and mask rules.
// The optional mask is borrowed on the same device. The returned tensor owns
// its device allocation and is ready to consume on return.
Result<CudaTensor> cuda_scaled_dot_product_attention(
    const CudaTensor& query, const CudaTensor& key, const CudaTensor& value,
    const CudaTensor* mask = nullptr, bool causal = false,
    std::size_t causal_offset = 0, std::size_t max_bytes = default_max_bytes);

// Pack and transfer host views, execute on the chosen CUDA device, and return
// owning host output.
Result<Tensor> cuda_scaled_dot_product_attention(TensorView query, TensorView key,
    TensorView value, AttentionOptions options = {}, int device = 0);
#endif
} // namespace cx::tensor
