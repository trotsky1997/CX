// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "random.hpp"
#include <cstddef>
#include <cstdint>
#include <stop_token>

namespace cx::tensor {

// Limits apply independently to each allocated tensor. Cancellation is checked
// before allocation and periodically while processing elements.
struct DropoutOptions {
    std::size_t max_bytes = default_max_bytes;
    std::stop_token stop{};
};

// Seeded CPU dropout. Input must be F32. Supported layouts are those accepted
// by required_bytes and read_f32. Output and U8 mask own contiguous storage.
// Rate must be finite and in [0, 1). Each training element draws one uniform01
// sample when rate > 0. Inference and rate zero copy the input and retain all
// elements. Each call starts a fresh RandomGenerator with the supplied seed.
Result<DropoutResult> dropout(TensorView input, float rate,
                              std::uint32_t seed, bool training,
                              DropoutOptions options = {});

// Apply a saved U8 mask to an F32 gradient using inverted dropout scaling.
// Shapes must match and mask values must be 0 or 1. For inference use rate 0.
// The explicit options argument preserves the existing three-argument API.
Result<Tensor> dropout_backward(TensorView gradient, TensorView mask, float rate,
                                DropoutOptions options);

} // namespace cx::tensor
