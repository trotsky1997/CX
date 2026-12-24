#pragma once

#include "tensor.hpp"
#include <stop_token>

namespace cx::tensor {

// Computes the input gradient for layer_norm. input and output_gradient must
// have identical shapes. The returned F32 tensor owns its storage.
Result<Tensor> layer_norm_backward(TensorView input,
                                   TensorView output_gradient,
                                   std::size_t axis,
                                   float epsilon,
                                   std::stop_token stop = {});

// Computes the input gradient for rms_norm. input and output_gradient must
// have identical shapes. The returned F32 tensor owns its storage.
Result<Tensor> rms_norm_backward(TensorView input,
                                 TensorView output_gradient,
                                 std::size_t axis,
                                 float epsilon,
                                 std::stop_token stop = {});

} // namespace cx::tensor
