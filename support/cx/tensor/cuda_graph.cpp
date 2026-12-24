// SPDX-License-Identifier: Apache-2.0
#include "cuda_graph.hpp"
#include "cuda_buffer.hpp"
#include "cuda_matmul.hpp"
#include "cuda_ops.hpp"
#include "cuda_reduce.hpp"
#include "cuda_activation.hpp"
#include "cuda_softmax.hpp"
#include "cuda_norm.hpp"
#include "cuda_dropout.hpp"
#include "cuda_group_norm.hpp"
#include "cuda_batch_norm.hpp"
#include "cuda_log_softmax.hpp"
#include "cuda_resize2d.hpp"
#include "cuda_pool2d.hpp"
#include "cpu_detail.hpp"

#include <algorithm>

namespace cx::tensor {

Result<std::vector<Tensor>> execute_cuda_graph(
    const Graph& graph, std::span<const InputBinding> bindings,
    std::span<const NodeId> outputs, std::stop_token stop) {
    return detail::guard([&]() -> Result<std::vector<Tensor>> {
        const auto nodes = graph.nodes();
        if (stop.stop_requested())
            return detail::fail(ErrorCode::cancelled, "CUDA graph execution cancelled");

        std::vector<const TensorView*> supplied(nodes.size(), nullptr);
        for (const auto& binding : bindings) {
            if (binding.node >= nodes.size() || nodes[binding.node].op != GraphOp::input)
                return detail::fail(ErrorCode::graph, "Binding does not name a graph input");
            if (supplied[binding.node])
                return detail::fail(ErrorCode::graph, "Duplicate graph input binding");
            const auto& node = nodes[binding.node];
            if (binding.value.layout.dtype != node.dtype || binding.value.layout.shape != node.shape)
                return detail::fail(ErrorCode::incompatible_shape, "Input binding shape or dtype differs");
            if (auto status = detail::view_status(binding.value); !status)
                return std::unexpected(status.error());
            supplied[binding.node] = &binding.value;
        }

        std::vector<bool> needed(nodes.size(), false);
        std::vector<NodeId> pending;
        for (auto id : outputs) {
            if (id >= nodes.size())
                return detail::fail(ErrorCode::graph, "Graph output ID is outside the graph");
            pending.push_back(id);
        }
        while (!pending.empty()) {
            if (stop.stop_requested())
                return detail::fail(ErrorCode::cancelled, "CUDA graph execution cancelled");
            const auto id = pending.back();
            pending.pop_back();
            if (needed[id]) continue;
            needed[id] = true;
            for (auto dependency : nodes[id].inputs) {
                if (dependency >= id)
                    return detail::fail(ErrorCode::graph, "Graph dependency is not topologically prior");
                pending.push_back(dependency);
            }
        }

        // These graph nodes currently have CPU kernels only. Do not launch a
        // partial device graph before reporting its explicit backend boundary.
        for (std::size_t id = 0; id < nodes.size(); ++id) if (needed[id]) {
            switch (nodes[id].op) {
            case GraphOp::conv2d: case GraphOp::transpose: case GraphOp::reshape: case GraphOp::mean:
                return detail::fail(ErrorCode::unsupported, "Requested convolution/shape/mean/pooling graph node requires the CPU backend");
            case GraphOp::conv_transpose2d: case GraphOp::tensordot:
                return detail::fail(ErrorCode::unsupported, "Requested graph operation requires the CPU backend");
            default: break;
            }
        }
        std::vector<std::optional<Tensor>> values(nodes.size());
        bool device_checked = false;
        for (std::size_t id = 0; id < nodes.size(); ++id) {
            if (!needed[id]) continue;
            if (stop.stop_requested())
                return detail::fail(ErrorCode::cancelled, "CUDA graph execution cancelled");
            const auto& node = nodes[id];
            if (node.dtype != DType::f32)
                return detail::fail(ErrorCode::graph, "CUDA graph supports only F32 nodes");

            std::size_t arity = 0;
            switch (node.op) {
            case GraphOp::input:
            case GraphOp::constant: break;
            case GraphOp::add:
            case GraphOp::mul:
            case GraphOp::matmul: arity = 2; break;
            case GraphOp::group_norm: arity=3; break;
            case GraphOp::batch_norm: arity=5; break;
            case GraphOp::sum:
            case GraphOp::relu:
            case GraphOp::sigmoid:
            case GraphOp::silu:
            case GraphOp::gelu:
            case GraphOp::tanh:
            case GraphOp::softmax:
            case GraphOp::layer_norm:
            case GraphOp::log_softmax:
            case GraphOp::max_pool2d:
            case GraphOp::average_pool2d:
            case GraphOp::resize_nearest:
            case GraphOp::resize_bilinear:
            case GraphOp::dropout:
            case GraphOp::rms_norm: arity = 1; break;
            default:
                return detail::fail(ErrorCode::graph, "Unsupported CUDA graph operation");
            }
            if (node.inputs.size() != arity)
                return detail::fail(ErrorCode::graph, "Invalid CUDA graph operation arity");
            auto input = [&](std::size_t i) -> TensorView {
                return values[node.inputs[i]]->view();
            };
            if (arity && !device_checked) {
                auto count = cuda_device_count();
                if (!count) return std::unexpected(count.error());
                if (*count <= 0)
                    return detail::fail(ErrorCode::graph, "CUDA device unavailable");
                device_checked = true;
            }
            Result<Tensor> value = detail::fail(ErrorCode::graph, "Unknown CUDA graph operation");
            switch (node.op) {
            case GraphOp::input:
                if (!supplied[id])
                    return detail::fail(ErrorCode::graph, "Required graph input binding is absent");
                value = pack(*supplied[id]);
                break;
            case GraphOp::constant:
                if (!node.constant)
                    return detail::fail(ErrorCode::graph, "Constant node has no owning value");
                value = node.constant->clone();
                break;
            case GraphOp::add:
            case GraphOp::mul: {
                const auto& lhs = nodes[node.inputs[0]].shape;
                const auto& rhs = nodes[node.inputs[1]].shape;
                const bool scalar = std::all_of(rhs.begin(), rhs.end(),
                                                [](auto d) { return d == 1; });
                if (node.shape != lhs || (lhs != rhs && !scalar))
                    return detail::fail(ErrorCode::incompatible_shape,
                                        "CUDA binary requires matching shapes or a right scalar");
                value = cuda_binary(input(0), input(1), node.op == GraphOp::add
                    ? CudaBinaryOp::add : CudaBinaryOp::mul);
                break;
            }
            case GraphOp::matmul: {
                const auto& lhs = nodes[node.inputs[0]].shape;
                const auto& rhs = nodes[node.inputs[1]].shape;
                if (lhs.size() != 2 || rhs.size() != 2 || lhs[1] != rhs[0])
                    return detail::fail(ErrorCode::incompatible_shape,
                                        "CUDA matmul requires compatible rank-2 shapes");
                value = cuda_matmul(input(0), input(1));
                break;
            }
            case GraphOp::batch_norm:
                value=cuda_batch_norm_inference(input(0),input(1),input(2),input(3),input(4),node.parameters.epsilon);break;
            case GraphOp::group_norm:
                value=cuda_group_norm(input(0),node.parameters.groups,input(1),input(2),node.parameters.epsilon);
                break;
            case GraphOp::dropout: {
                auto result=cuda_dropout(input(0),node.parameters.dropout_rate,node.parameters.seed,
                    node.parameters.training,0,DropoutOptions{default_max_bytes,stop});
                if(!result)return std::unexpected(result.error());
                value=std::move(result->output);
                break;
            }
            case GraphOp::resize_nearest:
                value=cuda_resize2d_nearest(input(0),node.parameters.resize);break;
            case GraphOp::resize_bilinear:
                value=cuda_resize2d_bilinear(input(0),node.parameters.resize);break;
            case GraphOp::max_pool2d:
                value=cuda_pool2d(input(0),node.parameters.pooling,CudaPool2dOp::max);break;
            case GraphOp::average_pool2d:
                value=cuda_pool2d(input(0),node.parameters.pooling,CudaPool2dOp::average);break;
            case GraphOp::log_softmax:
                if(!node.parameters.axis)return detail::fail(ErrorCode::invalid_axis,"CUDA log softmax requires an axis");
                value=cuda_log_softmax(input(0),*node.parameters.axis);break;
            case GraphOp::sum:
                value = cuda_reduce(input(0), ReduceOp::sum, node.parameters.axis, node.parameters.keep_dims);
                break;
            case GraphOp::relu: value = cuda_activate(input(0), CudaActivationOp::relu); break;
            case GraphOp::sigmoid: value = cuda_activate(input(0), CudaActivationOp::sigmoid); break;
            case GraphOp::silu: value = cuda_activate(input(0), CudaActivationOp::silu); break;
            case GraphOp::gelu: value = cuda_activate(input(0), CudaActivationOp::gelu); break;
            case GraphOp::tanh: value = cuda_activate(input(0), CudaActivationOp::tanh); break;
            case GraphOp::softmax:
            case GraphOp::layer_norm:
            case GraphOp::rms_norm:
                if (!node.parameters.axis) return detail::fail(ErrorCode::graph, "CUDA normalization requires an axis");
                if (node.op == GraphOp::softmax) value = cuda_softmax(input(0), *node.parameters.axis);
                else if (node.op == GraphOp::layer_norm) value = cuda_layer_norm(input(0), *node.parameters.axis, node.parameters.epsilon);
                else value = cuda_rms_norm(input(0), *node.parameters.axis, node.parameters.epsilon);
                break;
            default: break;
            }
            if (!value) return std::unexpected(value.error());
            if (value->dtype() != node.dtype || value->shape() != node.shape)
                return detail::fail(ErrorCode::graph, "CUDA graph result differs from declared metadata");
            values[id].emplace(std::move(*value));
        }

        std::vector<Tensor> result;
        result.reserve(outputs.size());
        for (auto id : outputs) {
            if (stop.stop_requested())
                return detail::fail(ErrorCode::cancelled, "CUDA graph execution cancelled");
            auto copy = values[id]->clone();
            if (!copy) return std::unexpected(copy.error());
            result.push_back(std::move(*copy));
        }
        return result;
    });
}

} // namespace cx::tensor
