// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "tensor.hpp"
#include <stop_token>

namespace cx::tensor {

enum class Resize2dCoordinates { align_corners, half_pixel };
enum class Resize2dMethod { nearest, bilinear };

struct Resize2dOptions {
    std::size_t output_h = 1;
    std::size_t output_w = 1;
    Resize2dCoordinates coordinates = Resize2dCoordinates::half_pixel;
};

// NCHW CPU f32. Input byte strides may be noncontiguous, including zero
// strides, provided the complete layout fits in the borrowed storage.
// Output is an owning contiguous tensor. Spatial dimensions must be positive.
// align_corners maps the endpoints to the input endpoints, with coordinate 0
// for an output dimension of 1. half_pixel maps pixel centers and clamps to
// the input border. Nearest rounds to the closest input center, with ties
// toward the larger index. Bilinear interpolates the four neighboring values.
Result<Shape> resize2d_shape(const Shape& input, const Resize2dOptions& options);
Result<Tensor> resize2d(TensorView input, const Resize2dOptions& options,
                        Resize2dMethod method,
                        std::size_t max_bytes = default_max_bytes,
                        std::stop_token stop = {});
Result<Tensor> resize2d_nearest(TensorView input, const Resize2dOptions& options,
                                std::size_t max_bytes = default_max_bytes,
                                std::stop_token stop = {});
Result<Tensor> resize2d_bilinear(TensorView input, const Resize2dOptions& options,
                                 std::size_t max_bytes = default_max_bytes,
                                 std::stop_token stop = {});

} // namespace cx::tensor
