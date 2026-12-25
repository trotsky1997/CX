// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "tensor.hpp"
#include <stop_token>

namespace cx::tensor {

// NCHW pixel shuffle maps input [n, c*r*r + dy*r + dx, y, x]
// to output [n, c, y*r + dy, x*r + dx]. Pixel unshuffle
// applies the inverse mapping. The scale r must be positive.
Result<Shape> pixel_shuffle_shape(const Shape& input, std::size_t scale);
Result<Shape> pixel_unshuffle_shape(const Shape& input, std::size_t scale);

// Views of every supported CPU storage dtype may have arbitrary byte strides and offsets, including zero
// strides. The complete input layout must fit in the borrowed storage.
// Results own contiguous storage. max_bytes limits the output allocation.
Result<Tensor> pixel_shuffle(TensorView input, std::size_t scale,
                             std::size_t max_bytes = default_max_bytes,
                             std::stop_token stop = {});
Result<Tensor> pixel_unshuffle(TensorView input, std::size_t scale,
                               std::size_t max_bytes = default_max_bytes,
                               std::stop_token stop = {});

} // namespace cx::tensor
