// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cuda_buffer.hpp"
#include "cuda_stream.hpp"
#include <cstddef>

namespace cx::tensor {

// Both inputs must be contiguous CUDA tensors on the stream's device.
// The mask is U8 with values 0 or 1. Rate zero is used for inference.
// The returned F32 tensor owns its device storage. The operation completes
// on the supplied stream before returning, including mask validation.
Result<CudaTensor> cuda_dropout_backward(const CudaTensor& upstream,
    const CudaTensor& mask, float rate, CudaStream& stream,
    std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
