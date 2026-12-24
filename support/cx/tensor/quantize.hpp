#pragma once

#include "tensor.hpp"

#include <cstdint>
#include <vector>

namespace cx::tensor {

// CX-native block format; this is not a ggml binary layout. Each block holds
// 32 values. Q4 stores two signed two's-complement nibbles per byte: the even
// value index is the low nibble and the odd index is the high nibble. Values
// are in [-7, 7]; nibble -8 is reserved and never produced. Q8 stores one
// signed int8 value per element. The final partial block is zero padded.
enum class QuantizedFormat : std::uint8_t { q4_symmetric, q8_symmetric };

struct QuantizedTensor {
    Shape shape;
    QuantizedFormat format = QuantizedFormat::q8_symmetric;
    std::vector<float> scales;
    std::vector<std::uint8_t> bytes;
};

// Scale is max(abs(block))/7 for Q4 and /127 for Q8. An all-zero block has
// scale zero. Non-finite input and inconsistent owned layouts are errors.
Result<QuantizedTensor> quantize(TensorView input, QuantizedFormat format);
Result<Tensor> dequantize(const QuantizedTensor& input);

} // namespace cx::tensor
