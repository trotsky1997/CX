#pragma once

#include "convolution.hpp"

namespace cx::tensor {

struct ConvTranspose2DOptions {
    Spatial2D stride;
    Padding2D padding;
    Spatial2D dilation;
    Spatial2D output_padding{0, 0};
    std::size_t groups = 1;
    std::size_t max_bytes = default_max_bytes;
};

// Input is NCHW and weights are IOHW. I is the total input channel
// count and O is the output channel count per group. Bias has shape [Cout].
// All tensors must be f32. Borrowed views may have arbitrary valid byte strides.
// Each input sample contributes to output coordinates
// (input_position * stride + kernel_position * dilation - leading_padding).
// Output padding extends the trailing side of the output. It must be smaller
// than either stride or dilation on each axis. Negative output extents are
// rejected. Zero extents are supported.
// Products and compensated sums use F64 before one F32 narrowing per output.
// The result is an owning contiguous tensor, limited by max_bytes.
Result<Shape> conv_transpose2d_shape(const Shape& input, const Shape& weights,
                                    const ConvTranspose2DOptions& options = {});
Result<Tensor> conv_transpose2d(TensorView input, TensorView weights,
                               const ConvTranspose2DOptions& options = {},
                               std::optional<TensorView> bias = std::nullopt);

} // namespace cx::tensor
