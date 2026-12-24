#pragma once

#include "index_ops.hpp"

namespace cx::tensor {

enum class ScatterReduceOp { minimum, maximum, product, assign, sum, mean };

// Returns a new F32 tensor. Axis mode requires updates to have the same rank
// as base and one index per update along the selected axis. Full-index mode
// requires indices.shape == updates.shape == base.shape and each index names
// an element in base's logical row-major storage. include_base controls
// whether existing base values participate. Repeated destinations are handled
// in logical row-major update order; assign therefore keeps the last update.
// Sum and mean accumulate all updates, and mean divides by the participating
// contribution count (including base when requested). Empty groups keep base
// when included, otherwise zero.
// Supported layouts are those readable by read_f32/write_f32 (including their
// declared strides). Invalid axes, shapes, indices, dtypes, or layouts return
// an error. max_bytes limits the owning output allocation.
Result<Tensor> scatter_reduce(TensorView base, std::size_t axis,
                              const Indices& indices, TensorView updates,
                              ScatterReduceOp op, bool include_base = true,
                              std::size_t max_bytes = default_max_bytes);

Result<Tensor> scatter_reduce(TensorView base, const Indices& indices,
                              TensorView updates, ScatterReduceOp op,
                              bool include_base = true,
                              std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
