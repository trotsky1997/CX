#pragma once

#include <cx/tensor/tensor.hpp>
#include <cstddef>

namespace cx::tensor {

// Computes the rank-2 F32 product [m,k] * [k,n]. Inputs may have strided
// layouts; they are packed on the CPU. The result is contiguous CPU storage.
// Empty output and k == 0 return the mathematical zero result without using
// a CUDA device. Non-empty products require an available CUDA device.
Result<Tensor> cuda_matmul(TensorView lhs, TensorView rhs,
                           std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
