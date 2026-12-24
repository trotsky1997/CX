#pragma once

#include "quantize.hpp"
#include <cstddef>

namespace cx::tensor {

// Computes F32 [m, k] times CX-native quantized [k, n]. Quantized values are
// read directly from their scale and payload blocks; no dequantized matrix is
// allocated. The result is contiguous F32 [m, n].
Result<Tensor> quantized_matmul(
    TensorView a, const QuantizedTensor& b,
    std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
