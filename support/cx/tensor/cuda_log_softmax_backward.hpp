// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cuda_buffer.hpp"
#include "cuda_stream.hpp"

namespace cx::tensor {

// Computes dy - exp(y) * sum(dy) along axis from contiguous F32 log
// probabilities and upstream gradients. Keep the arguments and returned
// tensor alive until synchronization of the caller-owned stream.
Result<CudaTensor> cuda_log_softmax_backward(
    const CudaTensor& log_probabilities, const CudaTensor& upstream,
    std::size_t axis, CudaStream& stream,
    std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
