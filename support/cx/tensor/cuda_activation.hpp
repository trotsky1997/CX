#pragma once

#include <cx/tensor/tensor.hpp>

namespace cx::tensor {

enum class CudaActivationOp { relu, sigmoid, tanh, silu, gelu };

// Transfers an F32 view to CUDA and returns a contiguous CPU tensor.
// GELU uses the erf definition. NaNs propagate. SiLU and GELU at
// negative infinity return negative zero. The selected device is required
// even for empty tensors. Strided inputs are packed on the host.
Result<Tensor> cuda_activate(TensorView input, CudaActivationOp operation,
                             int device = 0, std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
