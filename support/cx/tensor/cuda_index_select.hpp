// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cuda_buffer.hpp"
#include <cstdint>
#include <span>

namespace cx::tensor {

// Selects rows along axis using host-provided indices. The result owns CUDA
// storage on the input device and preserves the input rank.
Result<CudaTensor> cuda_index_select(const CudaTensor& input, std::size_t axis,
                                     std::span<const std::int64_t> indices,
                                     std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
