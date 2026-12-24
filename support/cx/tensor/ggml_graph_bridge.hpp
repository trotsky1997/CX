#pragma once

#include "graph.hpp"

// Opaque ggml backend handle. The bridge borrows a supplied backend.
struct ggml_backend;

namespace cx::tensor {

enum class GgmlFallback { disabled, cpu };

struct GgmlGraphOptions {
    // Null selects a temporary ggml CPU backend when ggml support is enabled.
    ggml_backend* backend = nullptr;
    int threads = 1;
    GgmlFallback fallback = GgmlFallback::disabled;
};

// Define CX_TENSOR_GGML_BACKEND_ENABLED=1 when compiling the bridge with
// ggml and its CPU backend available. No ggml headers are required otherwise.
bool ggml_graph_bridge_available() noexcept;

// Execute the requested outputs and return owning CPU tensors in output order.
// Supported ggml operations include input, constant, add, sub, mul, div,
// relu, sigmoid, silu, tanh, reductions, reshape, transpose and rank-two
// matmul on nonempty F32 tensors of rank at most two. Softmax, layer/RMS
// normalization and axis-specific mean operate on the last logical axis.
// Floating-point results follow the chosen ggml backend's arithmetic.
// Elementwise binary operations require equal shapes. Other operations can
// use Graph::execute when CPU fallback is enabled. Invalid bindings and
// cancellation are reported as errors without retrying on the CPU.
// A supplied backend must remain alive throughout the call. Its thread
// configuration is unchanged. threads applies to a bridge-created CPU backend.
Result<std::vector<Tensor>> ggml_graph_execute(
    const Graph& graph, std::span<const InputBinding> bindings,
    std::span<const NodeId> outputs, GgmlGraphOptions options = {},
    std::stop_token stop = {});

} // namespace cx::tensor
