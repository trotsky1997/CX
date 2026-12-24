// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "activation.hpp"
#include "tensor.hpp"
#include <stop_token>

namespace cx::tensor {

enum class GatedFeedForwardOp { swiglu, geglu };

// Borrowed CPU F32 matrices in [input, output] orientation.
struct GatedFeedForwardWeights {
    TensorView gate;  // [hidden, intermediate]
    TensorView up;    // [hidden, intermediate]
    TensorView down;  // [intermediate, hidden]
};

struct GatedFeedForwardOptions {
    GatedFeedForwardOp operation = GatedFeedForwardOp::swiglu;
    // Cumulative payload of gate, up, activated gate, and product tensors.
    std::size_t max_workspace_bytes = default_max_bytes;
    std::size_t max_output_bytes = default_max_bytes;
    std::stop_token stop_token;
};

// Computes down(activation(input * gate) * (input * up)).
// Input has shape [..., tokens, hidden], with arbitrary leading batch axes.
// All dimensions must be positive. Weights are shared across batches. Views
// may be strided and must remain valid throughout the call. The result owns
// contiguous F32 storage. Cancellation is checked between operations.
Result<Tensor> gated_feed_forward(
    TensorView input, const GatedFeedForwardWeights& weights,
    const GatedFeedForwardOptions& options = {});

} // namespace cx::tensor
