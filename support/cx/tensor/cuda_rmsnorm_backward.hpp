// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cuda_buffer.hpp"
#include "cuda_stream.hpp"

namespace cx::tensor {

// Computes the input gradient of RMS normalization over contiguous last-axis
// vectors. Input and upstream must be F32 tensors with identical shapes.
// Epsilon must be finite and positive. The returned tensor owns device storage.
Result<CudaTensor> cuda_rms_norm_backward(const CudaTensor& input,
                                          const CudaTensor& upstream,
                                          float epsilon,
                                          CudaStream& stream,
                                          std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
