// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "dropout.hpp"

namespace cx::tensor {

// CUDA dropout uses a backend-specific deterministic stream. For each element,
// the keep decision is derived from seed and its contiguous logical index using
// the SplitMix64 finalizer; it is reproducible across calls and devices, but is
// not bit-for-bit compatible with the CPU RandomGenerator stream.
//
// Input is packed on the host when strided. Output and U8 mask are contiguous
// CPU tensors. The selected CUDA device is required, including for empty input.
Result<DropoutResult> cuda_dropout(TensorView input, float rate,
                                   std::uint32_t seed, bool training,
                                   int device = 0,
                                   DropoutOptions options = {});

// Applies a saved CUDA dropout mask to a gradient. Inference callers pass rate
// zero. Shape, dtype, and mask-value checks match dropout_backward.
Result<Tensor> cuda_dropout_backward(TensorView gradient, TensorView mask,
                                     float rate, int device = 0,
                                     DropoutOptions options = {});

} // namespace cx::tensor
