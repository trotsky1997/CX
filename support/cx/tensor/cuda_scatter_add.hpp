// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#if !defined(__CUDACC__)
#include "tensor.hpp"
#endif

namespace cx::tensor {

// Contiguous F32 scatter-add. Shapes and indices are host arrays.
// Axis mode uses one index per position along the update axis. Other
// dimensions must match the base. Full mode requires identical shapes and
// one flat destination index per update. Indices must be nonnegative.
// Untouched destinations retain their base values in both modes.
// When include_base is false, touched destinations start at zero.
// Duplicate additions use device atomics and may vary in rounding order.
// Returns zero on success. On failure, message receives a diagnostic when
// capacity is nonzero. The current CUDA device is used.
// The host entry point transfers all F32 arrays and returns host output.
int cuda_scatter_add_f32(const float* base, std::size_t base_count,
                         const float* updates, std::size_t update_count,
                         const std::int64_t* indices, std::size_t index_count,
                         const std::size_t* base_shape,
                         const std::size_t* update_shape, std::size_t rank,
                         std::size_t axis, bool full, bool include_base,
                         float* output, std::size_t output_count,
                         char* message, std::size_t capacity);

// Device entry point. F32 pointers must belong to the current CUDA device.
// Base and output may be identical. Updates must not overlap output.
// The call synchronizes before returning. Shapes and indices remain on host.
int cuda_scatter_add_device_f32(const float* base, std::size_t base_count,
                                const float* updates, std::size_t update_count,
                                const std::int64_t* indices, std::size_t index_count,
                                const std::size_t* base_shape,
                                const std::size_t* update_shape, std::size_t rank,
                                std::size_t axis, bool full, bool include_base,
                                float* output, std::size_t output_count,
                                char* message, std::size_t capacity);

#if !defined(__CUDACC__)
Result<Tensor> cuda_scatter_add(TensorView base,TensorView updates,
    std::span<const std::int64_t> indices,std::size_t axis,bool full=false,bool include_base=true);
#endif
} // namespace cx::tensor
