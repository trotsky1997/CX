#pragma once

#include "graph.hpp"
#include <span>
#include <stop_token>
#include <vector>

namespace cx::tensor {

// Reverse-mode differentiation for scalar F32 losses and F32 add/sub/mul/div,
// activations, softmax, layer normalization, RMS normalization, sum and
// broadcast-batched matmul nodes, multihead attention with an optional additive
// mask, NCHW conv2d (input/weights/optional bias), transpose/reshape, mean and
// max/average pooling. Max pooling uses first-max ties; NaN windows return an
// explicit unsupported derivative.
// Inputs are borrowed during the call;
// returned gradients own independent storage.
Result<std::vector<Tensor>> differentiate(const Graph& graph,
                                           std::span<const InputBinding> inputs,
                                           NodeId scalar_loss,
                                           std::span<const NodeId> wrt,
                                           std::stop_token stop = {});

// Reverse-mode vector-Jacobian product for an F32 output of any shape. Seed
// must be an F32 view with exactly the output shape (no broadcasting). It is
// borrowed during this call; the returned gradient values own their storage.
Result<std::vector<Tensor>> differentiate_seeded(const Graph& graph,
    std::span<const InputBinding> inputs, NodeId output, TensorView seed,
    std::span<const NodeId> wrt, std::stop_token stop = {});

} // namespace cx::tensor
