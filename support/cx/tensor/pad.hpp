// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "tensor.hpp"
#include <span>

namespace cx::tensor {

// Constant padding copies value_bytes into each padded element. The byte
// sequence must contain exactly one element of input.dtype(); this permits
// callers to specify constants for any supported dtype without conversion.
// Use pad_zero for the canonical all-zero representation, or pad_f32_value
// for a numeric constant on f32 tensors.
Result<Tensor> pad_constant(TensorView input,
                            std::span<const std::size_t> before,
                            std::span<const std::size_t> after,
                            std::span<const std::byte> value_bytes,
                            std::size_t max_bytes = default_max_bytes);

Result<Tensor> pad_zero(TensorView input,
                        std::span<const std::size_t> before,
                        std::span<const std::size_t> after,
                        std::size_t max_bytes = default_max_bytes);

Result<Tensor> pad_f32_value(TensorView input,
                             std::span<const std::size_t> before,
                             std::span<const std::size_t> after,
                             float value,
                             std::size_t max_bytes = default_max_bytes);

enum class PadMode { edge, reflect };

// Edge padding repeats the nearest endpoint. Reflect padding mirrors interior
// elements without repeating the endpoint. Reflect requires every non-empty
// input axis to have extent at least two; padding on a zero-length axis is
// invalid for either mode.
Result<Tensor> pad(TensorView input,
                  std::span<const std::size_t> before,
                  std::span<const std::size_t> after,
                  PadMode mode,
                  std::size_t max_bytes = default_max_bytes);

Result<Tensor> pad_edge(TensorView input,
                        std::span<const std::size_t> before,
                        std::span<const std::size_t> after,
                        std::size_t max_bytes = default_max_bytes);

Result<Tensor> pad_reflect(TensorView input,
                           std::span<const std::size_t> before,
                           std::span<const std::size_t> after,
                           std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
