#pragma once

#include <cx/tensor/tensor.hpp>

namespace cx::tensor {

enum class CudaBinaryOp { add, mul };

// Computes F32 elementwise add or multiply. Inputs must have matching shapes,
// or the right input may be a one-element scalar broadcast over the left.
// Strided inputs are packed on the CPU. The result owns CPU storage; this API
// explicitly transfers inputs to and output from the CUDA device.
// Returns an error when CUDA is unavailable or any CUDA operation fails.
Result<Tensor> cuda_binary(TensorView lhs, TensorView rhs, CudaBinaryOp op);

} // namespace cx::tensor
