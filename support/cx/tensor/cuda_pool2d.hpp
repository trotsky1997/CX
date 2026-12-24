#pragma once

#include <cx/tensor/pool.hpp>
#include <cuda_runtime_api.h>

namespace cx::tensor {

enum class CudaPool2dOp { max, average };

// Launch F32 NCHW pooling on the supplied CUDA stream. The pointers must refer
// to contiguous device buffers on the current device. The output buffer must
// hold pool2d_shape(input_shape, options) elements and must not overlap input.
// Returns launch errors immediately. The caller owns both buffers and must
// keep them alive until the stream has completed the operation.
cudaError_t cuda_pool2d_device(const float* input, float* output,
                              const Shape& input_shape,
                              const Pool2dOptions& options,
                              CudaPool2dOp operation, cudaStream_t stream);

// CPU tensor convenience API. Packs strided input, transfers it to the current
// CUDA device, and returns an owning CPU tensor after the operation completes.
Result<Tensor> cuda_pool2d(TensorView input, const Pool2dOptions& options,
                          CudaPool2dOp operation);

} // namespace cx::tensor
