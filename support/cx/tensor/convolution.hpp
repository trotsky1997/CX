#pragma once

#include "tensor.hpp"
#include <optional>

namespace cx::tensor {

struct Spatial2D {
    std::size_t h = 1;
    std::size_t w = 1;
};

struct Padding2D {
    std::size_t top = 0;
    std::size_t bottom = 0;
    std::size_t left = 0;
    std::size_t right = 0;
};

struct Conv2DOptions {
    Spatial2D stride;
    Padding2D padding;
    Spatial2D dilation;
    std::size_t groups = 1;
};

struct Pool2DOptions {
    Spatial2D kernel;
    Spatial2D stride;
    Padding2D padding;
    Spatial2D dilation;
};

enum class AverageDivisor {
    valid_elements,
    full_kernel
};

// Input is NCHW. Weights are OIHW, with I equal to input channels per group.
// Bias, when present, has shape [O]. Convolution uses cross-correlation.
// Products and compensated sums use F64 before one F32 narrowing.
// All tensors must be f32. Inputs may have arbitrary valid byte strides.
// Output dimensions use floor division and become zero if the effective
// kernel exceeds the padded input. Outputs are owning contiguous tensors.
Result<Shape> conv2d_shape(const Shape& input, const Shape& weights,
                           const Conv2DOptions& options = {});
Result<Tensor> conv2d(TensorView input, TensorView weights,
                      const Conv2DOptions& options = {},
                      std::optional<TensorView> bias = std::nullopt);

// Pooling operates independently on each NCHW channel. Dilation applies to
// kernel samples. Padding contributes no samples to max pooling. A window
// without valid samples returns -infinity for max and zero for average.
// AverageDivisor::full_kernel counts padded positions in the divisor.
// Average pooling sums in compensated F64 and divides before F32 narrowing.
// Max pooling propagates NaN from any valid sample.
Result<Shape> pool2d_shape(const Shape& input, const Pool2DOptions& options);
Result<Tensor> max_pool2d(TensorView input, const Pool2DOptions& options);
Result<Tensor> average_pool2d(TensorView input, const Pool2DOptions& options,
                              AverageDivisor divisor);

} // namespace cx::tensor
