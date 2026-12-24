#pragma once

#include "graph.hpp"

namespace cx::tensor {

// Executes the supported F32 graph subset using the CUDA operation wrappers.
// Inputs and results use host storage. Each wrapper may transfer its operands
// and result between host and device. Outputs are owning tensors in requested order.
Result<std::vector<Tensor>> execute_cuda_graph(
    const Graph& graph, std::span<const InputBinding> bindings,
    std::span<const NodeId> outputs, std::stop_token stop = {});

} // namespace cx::tensor
