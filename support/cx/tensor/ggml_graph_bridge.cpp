#include "ggml_graph_bridge.hpp"
#include "cpu_detail.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#ifndef CX_TENSOR_GGML_BACKEND_ENABLED
#define CX_TENSOR_GGML_BACKEND_ENABLED 0
#endif

#if CX_TENSOR_GGML_BACKEND_ENABLED
#include <ggml.h>
#include <ggml-alloc.h>
#include <ggml-backend.h>
#include <ggml-cpu.h>
#endif

namespace cx::tensor {
namespace {

std::unexpected<Error> bridge_error(ErrorCode code, std::string message) {
    return std::unexpected(Error{code, std::move(message)});
}

#if CX_TENSOR_GGML_BACKEND_ENABLED
struct ContextDeleter {
    void operator()(ggml_context* p) const noexcept { if (p) ggml_free(p); }
};
struct BackendDeleter {
    void operator()(ggml_backend* p) const noexcept { if (p) ggml_backend_free(p); }
};
struct BufferDeleter {
    void operator()(ggml_backend_buffer* p) const noexcept {
        if (p) ggml_backend_buffer_free(p);
    }
};

bool supported_op(GraphOp op) {
    switch (op) {
    case GraphOp::input: case GraphOp::constant: case GraphOp::add:
    case GraphOp::sub: case GraphOp::mul: case GraphOp::div:
    case GraphOp::relu: case GraphOp::sum: case GraphOp::matmul:
    case GraphOp::sigmoid: case GraphOp::silu: case GraphOp::tanh:
    case GraphOp::softmax: case GraphOp::layer_norm: case GraphOp::rms_norm:
    case GraphOp::transpose: case GraphOp::reshape: case GraphOp::mean:
        return true;
    default: return false;
    }
}

// ggml uses signed dimensions and byte strides. Check the complete byte
// count before constructing tensors, including on platforms with smaller size_t.
Result<std::size_t> bridge_count(const Shape& shape) {
    std::size_t count = 1;
    for (auto extent : shape) {
        if (!extent || extent > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) ||
            count > std::numeric_limits<std::size_t>::max() / extent)
            return bridge_error(ErrorCode::invalid_data, "invalid ggml tensor extent");
        count *= extent;
    }
    if (count > static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max()) / sizeof(float))
        return bridge_error(ErrorCode::invalid_data, "ggml tensor is too large");
    return count;
}

// Read logical row-major values, including views with noncontiguous strides.
Result<void> upload(ggml_tensor* dst, TensorView src, std::size_t count) {
    std::vector<float> data(count);
    const auto& shape = src.shape();
    std::array<std::size_t, 2> index{};
    for (std::size_t i = 0; i < count; ++i) {
        if (shape.size() == 1) index[0] = i;
        if (shape.size() == 2) {
            index[0] = i / shape[1];
            index[1] = i % shape[1];
        }
        auto value = read_f32(src, std::span<const std::size_t>(index.data(), shape.size()));
        if (!value) return std::unexpected(value.error());
        data[i] = *value;
    }
    ggml_backend_tensor_set(dst, data.data(), 0, count * sizeof(float));
    return {};
}
#endif
} // namespace

bool ggml_graph_bridge_available() noexcept {
#if CX_TENSOR_GGML_BACKEND_ENABLED
    return true;
#else
    return false;
#endif
}

Result<std::vector<Tensor>> ggml_graph_execute(
    const Graph& graph, std::span<const InputBinding> bindings,
    std::span<const NodeId> outputs, GgmlGraphOptions options, std::stop_token stop) {
    auto fallback = [&](std::string reason) -> Result<std::vector<Tensor>> {
        if (stop.stop_requested())
            return bridge_error(ErrorCode::cancelled, "graph execution cancelled");
        if (options.fallback == GgmlFallback::cpu)
            return graph.execute(bindings, outputs, stop);
        return bridge_error(ErrorCode::device, std::move(reason));
    };
    if (stop.stop_requested())
        return bridge_error(ErrorCode::cancelled, "graph execution cancelled");
    if (options.threads < 1 || options.threads > 256)
        return bridge_error(ErrorCode::invalid_data, "invalid ggml thread count");

    const auto nodes = graph.nodes();
    std::vector<bool> needed(nodes.size(), false);
    std::vector<TensorView const*> values(nodes.size(), nullptr);
    for (auto id : outputs) {
        if (id >= nodes.size())
            return bridge_error(ErrorCode::invalid_data, "invalid graph output");
        needed[id] = true;
    }
    for (const auto& binding : bindings) {
        if (binding.node >= nodes.size() || nodes[binding.node].op != GraphOp::input ||
            values[binding.node] || binding.value.dtype() != nodes[binding.node].dtype ||
            binding.value.shape() != nodes[binding.node].shape)
            return bridge_error(ErrorCode::invalid_data, "invalid graph input binding");
        if (auto status = detail::view_status(binding.value); !status)
            return std::unexpected(status.error());
        values[binding.node] = &binding.value;
    }
    for (std::size_t i = nodes.size(); i-- > 0;) {
        if (!needed[i]) continue;
        for (auto input : nodes[i].inputs) {
            if (input >= i)
                return bridge_error(ErrorCode::invalid_data, "graph is not topologically ordered");
            needed[input] = true;
        }
        if (nodes[i].op == GraphOp::input && !values[i])
            return bridge_error(ErrorCode::invalid_data, "missing graph input binding");
        if (nodes[i].op == GraphOp::constant && !nodes[i].constant)
            return bridge_error(ErrorCode::invalid_data, "missing graph constant");
    }
    if (outputs.empty()) return std::vector<Tensor>{};

#if !CX_TENSOR_GGML_BACKEND_ENABLED
    return fallback("ggml backend support is not enabled");
#else
    std::vector<std::size_t> counts(nodes.size());
    std::size_t count_nodes = 0;
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        if (!needed[i]) continue;
        ++count_nodes;
        const auto& node = nodes[i];
        if (!supported_op(node.op) || node.dtype != DType::f32 || node.shape.size() > 2)
            return fallback("unsupported ggml graph operation or tensor type");
        auto count = bridge_count(node.shape);
        if (!count) return fallback("unsupported ggml tensor extent");
        counts[i] = *count;
        const auto arity = node.inputs.size();
        switch (node.op) {
        case GraphOp::input: case GraphOp::constant:
            if (arity != 0) return bridge_error(ErrorCode::invalid_data, "invalid leaf arity");
            break;
        case GraphOp::sum:
            if (arity != 1) return bridge_error(ErrorCode::invalid_data, "invalid sum arity");
            if (node.parameters.axis || node.parameters.keep_dims)
                return fallback("ggml bridge sum requires all axes without retained dimensions");
            break;
        case GraphOp::relu:
        case GraphOp::sigmoid: case GraphOp::silu: case GraphOp::tanh:
        case GraphOp::reshape: case GraphOp::transpose:
            if (arity != 1) return bridge_error(ErrorCode::invalid_data, "invalid unary arity");
            break;
        case GraphOp::softmax: case GraphOp::layer_norm: case GraphOp::rms_norm:
            if (arity != 1) return bridge_error(ErrorCode::invalid_data, "invalid unary arity");
            if (!node.parameters.axis || *node.parameters.axis + 1 != nodes[node.inputs[0]].shape.size())
                return fallback("ggml bridge axis operation requires the last axis");
            break;
        case GraphOp::mean:
            if (arity != 1) return bridge_error(ErrorCode::invalid_data, "invalid mean arity");
            if (node.parameters.axis && *node.parameters.axis + 1 != nodes[node.inputs[0]].shape.size())
                return fallback("ggml bridge mean requires the last axis or all axes");
            break;
        case GraphOp::matmul:
            if (arity != 2) return bridge_error(ErrorCode::invalid_data, "invalid matmul arity");
            if (nodes[node.inputs[0]].shape.size() != 2 || nodes[node.inputs[1]].shape.size() != 2)
                return fallback("ggml bridge requires rank-two matmul");
            break;
        default:
            if (arity != 2) return bridge_error(ErrorCode::invalid_data, "invalid binary arity");
            if (nodes[node.inputs[0]].shape != node.shape || nodes[node.inputs[1]].shape != node.shape)
                return fallback("ggml bridge requires equal elementwise shapes");
            break;
        }
    }
    // Matmul needs a transpose and a contiguous copy of its right operand.
    // Allow space for these and for the forward graph's leaf and operation nodes.
    constexpr std::size_t max_graph_nodes = 65536;
    if (count_nodes > (max_graph_nodes - 16) / 4)
        return fallback("ggml graph exceeds bridge node limit");
    const std::size_t capacity = count_nodes * 4 + 16;
    const auto graph_bytes = ggml_graph_overhead_custom(capacity, false);
    const auto tensor_bytes = ggml_tensor_overhead();
    if (tensor_bytes == 0 || capacity > (std::numeric_limits<std::size_t>::max() - graph_bytes) / tensor_bytes)
        return bridge_error(ErrorCode::allocation, "ggml context size overflow");
    std::unique_ptr<ggml_backend, BackendDeleter> owned_backend;
    auto* backend = options.backend;
    if (!backend) {
        owned_backend.reset(ggml_backend_cpu_init());
        backend = owned_backend.get();
        if (!backend) return fallback("ggml CPU backend initialization failed");
        ggml_backend_cpu_set_n_threads(backend, options.threads);
    }
    ggml_init_params params{};
    params.mem_size = graph_bytes + capacity * tensor_bytes;
    params.no_alloc = true;
    std::unique_ptr<ggml_context, ContextDeleter> ctx(ggml_init(params));
    if (!ctx) return bridge_error(ErrorCode::allocation, "ggml context allocation failed");
    auto* forward = ggml_new_graph_custom(ctx.get(), capacity, false);
    std::vector<ggml_tensor*> tensors(nodes.size(), nullptr);
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        if (!needed[i]) continue;
        if (stop.stop_requested()) return bridge_error(ErrorCode::cancelled, "graph execution cancelled");
        const auto& node = nodes[i];
        auto* a = node.inputs.empty() ? nullptr : tensors[node.inputs[0]];
        auto* b = node.inputs.size() < 2 ? nullptr : tensors[node.inputs[1]];
        const auto logical_reshape = [&](ggml_tensor* tensor) {
            if (node.shape.size() == 2)
                return ggml_reshape_2d(ctx.get(), tensor,
                    static_cast<std::int64_t>(node.shape[1]),
                    static_cast<std::int64_t>(node.shape[0]));
            return ggml_reshape_1d(ctx.get(), tensor, static_cast<std::int64_t>(counts[i]));
        };
        switch (node.op) {
        case GraphOp::input: case GraphOp::constant:
            if (node.shape.size() == 2)
                tensors[i] = ggml_new_tensor_2d(ctx.get(), GGML_TYPE_F32,
                    static_cast<std::int64_t>(node.shape[1]), static_cast<std::int64_t>(node.shape[0]));
            else
                tensors[i] = ggml_new_tensor_1d(ctx.get(), GGML_TYPE_F32,
                    static_cast<std::int64_t>(counts[i]));
            break;
        case GraphOp::add: tensors[i] = ggml_add(ctx.get(), a, b); break;
        case GraphOp::sub: tensors[i] = ggml_sub(ctx.get(), a, b); break;
        case GraphOp::mul: tensors[i] = ggml_mul(ctx.get(), a, b); break;
        case GraphOp::div: tensors[i] = ggml_div(ctx.get(), a, b); break;
        case GraphOp::relu: tensors[i] = ggml_relu(ctx.get(), a); break;
        case GraphOp::sum: tensors[i] = ggml_sum(ctx.get(), a); break;
        case GraphOp::sigmoid: tensors[i] = ggml_sigmoid(ctx.get(), a); break;
        case GraphOp::silu: tensors[i] = ggml_silu(ctx.get(), a); break;
        case GraphOp::tanh: tensors[i] = ggml_tanh(ctx.get(), a); break;
        case GraphOp::softmax: tensors[i] = ggml_soft_max(ctx.get(), a); break;
        case GraphOp::layer_norm: tensors[i] = ggml_norm(ctx.get(), a, node.parameters.epsilon); break;
        case GraphOp::rms_norm: tensors[i] = ggml_rms_norm(ctx.get(), a, node.parameters.epsilon); break;
        case GraphOp::reshape: tensors[i] = logical_reshape(ggml_cont(ctx.get(), a)); break;
        case GraphOp::transpose:
            tensors[i] = node.parameters.permutation == Shape{1, 0}
                ? ggml_cont(ctx.get(), ggml_transpose(ctx.get(), a)) : a;
            break;
        case GraphOp::mean: {
            ggml_tensor* reduced;
            if (node.parameters.axis) {
                reduced = ggml_mean(ctx.get(), a);
            } else {
                reduced = ggml_scale(ctx.get(), ggml_sum(ctx.get(), a),
                    1.0f / static_cast<float>(counts[node.inputs[0]]));
            }
            tensors[i] = logical_reshape(reduced);
            break;
        }
        case GraphOp::matmul: {
            auto* weight = ggml_cont(ctx.get(), ggml_transpose(ctx.get(), b));
            tensors[i] = ggml_mul_mat(ctx.get(), weight, a);
            break;
        }
        default: return fallback("unsupported ggml operation");
        }
        if (!tensors[i]) return bridge_error(ErrorCode::allocation, "ggml tensor creation failed");
    }
    for (auto id : outputs) ggml_build_forward_expand(forward, tensors[id]);
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        if (needed[i] && nodes[i].op != GraphOp::input && nodes[i].op != GraphOp::constant &&
            tensors[i]->op != GGML_OP_NONE && !ggml_backend_supports_op(backend, tensors[i]))
            return fallback("selected ggml backend does not support a graph operation");
        // The explicit transpose and contiguous copy used by matmul are also
        // included in the forward graph and checked below.
    }
    for (int i = 0; i < ggml_graph_n_nodes(forward); ++i) {
        auto* op = ggml_graph_node(forward, i);
        if (!ggml_backend_supports_op(backend, op))
            return fallback("selected ggml backend does not support a graph operation");
    }
    std::unique_ptr<ggml_backend_buffer, BufferDeleter> buffer(
        ggml_backend_alloc_ctx_tensors(ctx.get(), backend));
    if (!buffer) return bridge_error(ErrorCode::allocation, "ggml backend buffer allocation failed");
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        if (!needed[i]) continue;
        if (stop.stop_requested()) return bridge_error(ErrorCode::cancelled, "graph execution cancelled");
        const auto& node = nodes[i];
        if (node.op == GraphOp::input || node.op == GraphOp::constant) {
            TensorView src = node.op == GraphOp::input ? *values[i] : node.constant->view();
            auto result = upload(tensors[i], src, counts[i]);
            if (!result) return std::unexpected(result.error());
        }
    }
    if (stop.stop_requested()) return bridge_error(ErrorCode::cancelled, "graph execution cancelled");
    if (ggml_backend_graph_compute(backend, forward) != GGML_STATUS_SUCCESS)
        return fallback("ggml backend graph execution failed");
    if (stop.stop_requested()) return bridge_error(ErrorCode::cancelled, "graph execution cancelled");
    std::vector<Tensor> result;
    result.reserve(outputs.size());
    for (auto id : outputs) {
        auto out = Tensor::allocate(DType::f32, nodes[id].shape);
        if (!out) return std::unexpected(out.error());
        auto bytes = out->view().storage;
        ggml_backend_tensor_get(tensors[id], bytes.data(), 0, counts[id] * sizeof(float));
        if (stop.stop_requested()) return bridge_error(ErrorCode::cancelled, "graph execution cancelled");
        result.push_back(std::move(*out));
    }
    return result;
#endif
}

} // namespace cx::tensor
