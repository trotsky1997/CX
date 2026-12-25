// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "tensor.hpp"
#include <cstdint>
#include <random>

namespace cx::tensor {

// Owning CPU random stream. The engine is specified by the C++ standard.
// Each uniform draw uses the high 24 bits of one mt19937 result. Normal
// draws use two engine results per element with the Box-Muller transform.
// Normal results may differ slightly across math libraries and platforms.
// Copying a generator copies its current stream position. Sharing a mutable
// generator between threads requires external synchronization.
class RandomGenerator {
    std::mt19937 engine_;
public:
    explicit RandomGenerator(std::uint32_t seed) : engine_(seed) {}
    void seed(std::uint32_t value) { engine_.seed(value); }
    std::uint32_t next_u32() { return static_cast<std::uint32_t>(engine_()); }
    float uniform01() { return static_cast<float>(next_u32() >> 8) * 0x1p-24f; }
};

// Allocate an f32 tensor in row-major order. Empty shapes represent scalars;
// dimensions of zero produce empty tensors without consuming random draws.
// Uniform requires finite low < high and samples from [low, high).
Result<Tensor> uniform(Shape shape, float low, float high, RandomGenerator& rng);

// Normal requires a finite mean and finite standard deviation >= 0.
// A zero standard deviation fills the tensor with mean without drawing.
// Samples outside the finite f32 range are reported as errors without
// advancing the caller-owned random stream.
Result<Tensor> normal(Shape shape, float mean, float stddev, RandomGenerator& rng);

struct DropoutResult {
    Tensor output;
    Tensor mask;
};

// Input must be f32. Probability must be finite and in [0, 1).
// The u8 mask has the input shape, with 1 for retained elements and 0 for
// dropped elements. Training uses inverted dropout scaling. Inference and
// p == 0 copy the input and produce an all-one mask without drawing.
Result<DropoutResult> dropout(TensorView input, float p, RandomGenerator& rng, bool training);

// Gradient must be f32 and mask must be u8 with identical shapes. Mask
// values must be 0 or 1. Applies the same inverted scaling as training.
// For inference, pass p == 0 to obtain the identity gradient.
Result<Tensor> dropout_backward(TensorView gradient, TensorView mask, float p);

} // namespace cx::tensor
