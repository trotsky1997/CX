#pragma once

#include "half.hpp"
#include "tensor.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace cx::tensor {

// GGML row-block encodings. Each block represents 32 values and begins with
// an IEEE-754 binary16 scale stored little-endian. Q4_0 blocks are 18 bytes;
// Q8_0 blocks are 34 bytes. Encoding accepts only F32 tensors whose final
// dimension is a positive multiple of 32. Invalid dtype, shape, non-finite
// input or unrepresentable binary16 scale returns a typed expected error.
// A nonzero block whose scale rounds to binary16 zero is unrepresentable.
// A genuinely zero block is valid. Input values are read in logical row-major order.
struct QuantizedRows {
    Shape shape;
    std::vector<std::uint8_t> bytes;
};

Result<QuantizedRows> quantize_q4_0(TensorView source, std::size_t max_bytes = default_max_bytes);
Result<QuantizedRows> quantize_q8_0(TensorView source, std::size_t max_bytes = default_max_bytes);

// Decode the bytes into an owning contiguous F32 tensor. Returns an error
// for invalid row shapes, mismatched payload lengths or nonfinite scales.
// CPU decoding requires finite binary16 scales, as does the encoder.
Result<Tensor> dequantize_q4_0(Shape shape, std::span<const std::uint8_t> bytes,
                               std::size_t max_bytes = default_max_bytes);
Result<Tensor> dequantize_q8_0(Shape shape, std::span<const std::uint8_t> bytes,
                               std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
