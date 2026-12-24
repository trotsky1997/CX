#pragma once

#include "tensor.hpp"
#include <optional>

namespace cx::tensor {

struct Pool2dOptions {
    std::size_t kernel_h = 1;
    std::size_t kernel_w = 1;
    std::size_t stride_h = 1;
    std::size_t stride_w = 1;
    std::size_t padding_top = 0;
    std::size_t padding_bottom = 0;
    std::size_t padding_left = 0;
    std::size_t padding_right = 0;
    std::optional<bool> count_include_pad = std::nullopt;
};

// Pooling operates on NCHW rank-4 CPU tensors. Output dimensions use floor
// division. Padding is excluded from average divisors by default; set
// count_include_pad to true to include padded positions. Max pooling ignores
// padding and propagates NaN from any valid sample. A requested window with no
// input samples is an invalid shape. CPU pooling supports f32 tensors.
Result<Shape> pool2d_shape(const Shape& input, const Pool2dOptions& options);
Result<Tensor> max_pool2d(TensorView input, const Pool2dOptions& options);
Result<Tensor> average_pool2d(TensorView input, const Pool2dOptions& options);

} // namespace cx::tensor
