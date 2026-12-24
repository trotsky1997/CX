// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "tensor.hpp"
#include <span>

namespace cx::tensor {

// Materialize a contiguous, owning tensor. Repetitions must have exactly
// the input rank. Each output extent is input_extent * repetitions[d].
// An empty repetition shape tiles a scalar into a scalar.
Result<Tensor> tile(TensorView input, Shape repetitions,
                    std::size_t max_bytes = default_max_bytes);

// Repeat each slice along axis consecutively. Counts are nonnegative and
// must contain exactly one entry per input slice on that axis. Zero counts
// omit slices. All other dimensions and the input dtype are preserved.
Result<Tensor> repeat_interleave(TensorView input, std::size_t axis,
                                 std::span<const std::size_t> counts,
                                 std::size_t max_bytes = default_max_bytes);

// Repeat every slice the same number of times. Axis must be within rank,
// including when count is zero. Scalars have no valid axis.
Result<Tensor> repeat_interleave(TensorView input, std::size_t axis,
                                 std::size_t count,
                                 std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
