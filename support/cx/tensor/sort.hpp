// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "index_ops.hpp"
#include "tensor.hpp"
#include <cstddef>

namespace cx::tensor {

enum class SortOrder { ascending, descending };
enum class TopKMode { largest, smallest };

// Both operations sort F32 values independently along axis. NaNs are placed
// last in either direction. Equal values (including signed zeros and NaNs)
// retain their original axis order. Indices are positions along the input axis.
// Values and indices own their storage and have the same logical shape.
// max_bytes limits their combined logical F32 + I64 result storage.
struct SortResult {
    Tensor values;
    Indices indices;
};

// Preserve the input shape. The input may be a strided borrowed view.
Result<SortResult> sort(TensorView input, std::size_t axis,
                        SortOrder order = SortOrder::ascending,
                        std::size_t max_bytes = default_max_bytes);

// Replace the selected extent with k. Results are sorted largest first or
// smallest first. Require k <= the input extent along axis, including for
// empty tensors. k == 0 produces an empty result.
Result<SortResult> top_k(TensorView input, std::size_t axis, std::size_t k,
                         TopKMode mode = TopKMode::largest,
                         std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
