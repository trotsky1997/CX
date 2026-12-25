#pragma once
#include "tensor.hpp"
#include <cstdint>
#include <span>
#include <vector>

namespace cx::tensor {

// Owns the indices and their logical row-major shape.
struct Indices {
    Shape shape;
    std::vector<std::int64_t> values;
    std::span<const std::int64_t> span() const noexcept { return values; }
};

// Gather uses one index per output element. Non-axis dimensions may be
// smaller than the corresponding input dimensions.
Result<Tensor> gather(TensorView input, std::size_t axis, const Indices& indices,
                      std::size_t max_bytes = default_max_bytes);

// Select uses a one-dimensional index list and preserves the input rank.
Result<Tensor> index_select(TensorView input, std::size_t axis,
                           std::span<const std::int64_t> indices,
                           std::size_t max_bytes = default_max_bytes);

// Updates have the same rank as base. Repeated indices are accumulated in
// logical row-major order per destination with compensated double sums
// narrowed once to the new F32 tensor. The index order workspace is bounded
// independently from max_bytes (the owning result budget).
Result<Tensor> scatter_add(TensorView base, std::size_t axis,
                          std::span<const std::int64_t> indices, TensorView updates,
                          std::size_t max_bytes = default_max_bytes);

// Assign the half-open, positive-step slice into a new tensor. Values must
// match the slice shape exactly. All borrowed inputs remain unchanged.
Result<Tensor> slice_assign(TensorView base, std::size_t axis,
                            std::size_t first, std::size_t last, std::size_t step,
                            TensorView values, std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
