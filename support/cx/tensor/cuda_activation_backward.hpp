// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cuda_activation.hpp"
#include "cuda_buffer.hpp"
#include "cuda_stream.hpp"

namespace cx::tensor {

// Compute upstream * activation'(input) on the stream's device. Both tensors
// must be valid, contiguous F32 tensors with identical shapes and devices.
// The result owns device storage. The caller must keep all three tensors alive
// until the stream has completed the operation. Synchronize the stream to
// observe asynchronous execution errors.
Result<CudaTensor> cuda_activation_backward(
    const CudaTensor& input, const CudaTensor& upstream,
    CudaActivationOp operation, CudaStream& stream,
    std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
