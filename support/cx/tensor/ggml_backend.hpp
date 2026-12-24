#pragma once

#include "tensor.hpp"

namespace cx::tensor {

// Computes A[m,k] * B[k,n] with ggml's CPU backend. Inputs may be strided;
// the adapter packs them before handing contiguous F32 data to ggml.
// The operation is bounded by max_bytes, including packed operands and a
// conservative allowance for ggml context and graph overhead.
Result<Tensor> ggml_matmul(TensorView a, TensorView b, int threads = 1,
                           std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
