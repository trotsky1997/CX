// SPDX-License-Identifier: Apache-2.0
#include "graph.hpp"
#include "ops.hpp"
#include "reduce.hpp"
#include "matmul.hpp"
#include "activation.hpp"
#include "nn.hpp"
#include "convolution_transpose.hpp"
#include "group_norm.hpp"
#include "batch_norm.hpp"
#include "dropout.hpp"
#include "log_softmax.hpp"
#include "tensordot.hpp"
#include "multihead_attention.hpp"
#include "cpu_detail.hpp"

namespace cx::tensor {

Result<std::vector<Tensor>> Graph::execute(std::span<const InputBinding> bindings,
                                          std::span<const NodeId> outputs, std::stop_token stop) const {
    return detail::guard([&]() -> Result<std::vector<Tensor>> {
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Graph execution cancelled");
        std::vector<const TensorView*> supplied(nodes_.size(), nullptr);
        for (const auto& binding : bindings) {
            if (binding.node >= nodes_.size() || nodes_[binding.node].op != GraphOp::input)
                return detail::fail(ErrorCode::graph, "Binding does not name a graph input");
            if (supplied[binding.node]) return detail::fail(ErrorCode::graph, "Duplicate graph input binding");
            if (binding.value.layout.dtype != nodes_[binding.node].dtype ||
                binding.value.layout.shape != nodes_[binding.node].shape)
                return detail::fail(ErrorCode::incompatible_shape, "Input binding shape or dtype differs");
            if (auto status = detail::view_status(binding.value); !status) return std::unexpected(status.error());
            supplied[binding.node] = &binding.value;
        }
        std::vector<bool> needed(nodes_.size(), false);
        std::vector<NodeId> pending;
        for (auto id : outputs) {
            if (id >= nodes_.size()) return detail::fail(ErrorCode::graph, "Graph output ID is outside the graph");
            pending.push_back(id);
        }
        while (!pending.empty()) {
            auto id = pending.back();
            pending.pop_back();
            if (needed[id]) continue;
            needed[id] = true;
            for (auto dependency : nodes_[id].inputs) {
                if (dependency >= id)
                    return detail::fail(ErrorCode::graph, "Graph dependency is not topologically prior");
                pending.push_back(dependency);
            }
        }
        std::vector<std::optional<Tensor>> values(nodes_.size());
        for (std::size_t id = 0; id < nodes_.size(); ++id) {
            if (!needed[id]) continue;
            if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Graph execution cancelled");
            const auto& node = nodes_[id];
            Result<Tensor> value = detail::fail(ErrorCode::graph, "Unknown graph operation");
            auto input = [&](std::size_t i) -> TensorView { return values[node.inputs[i]]->view(); };
            switch (node.op) {
            case GraphOp::input:
                if (!supplied[id]) return detail::fail(ErrorCode::graph, "Required graph input binding is absent");
                value = pack(*supplied[id]);
                break;
            case GraphOp::constant:
                if (!node.constant) return detail::fail(ErrorCode::graph, "Constant node has no owning value");
                value = node.constant->clone();
                break;
            case GraphOp::add: value = binary(BinaryOp::add, input(0), input(1)); break;
            case GraphOp::sub: value = binary(BinaryOp::sub, input(0), input(1)); break;
            case GraphOp::mul: value = binary(BinaryOp::mul, input(0), input(1)); break;
            case GraphOp::div: value = binary(BinaryOp::div, input(0), input(1)); break;
            case GraphOp::matmul: value = matmul(input(0), input(1)); break;
            case GraphOp::relu: value = unary(UnaryOp::relu, input(0)); break;
            case GraphOp::sum: value = reduce(input(0), ReduceOp::sum, node.parameters.axis, node.parameters.keep_dims); break;
            case GraphOp::mean: value = reduce(input(0), ReduceOp::mean, node.parameters.axis, node.parameters.keep_dims); break;
            case GraphOp::max_pool2d: value = max_pool2d(input(0), node.parameters.pooling); break;
            case GraphOp::average_pool2d: value = average_pool2d(input(0), node.parameters.pooling); break;
            case GraphOp::transpose:
            case GraphOp::reshape: {
                auto source = input(0);
                auto layout = node.op == GraphOp::transpose
                    ? transpose(source.layout, node.parameters.permutation)
                    : reshape(source.layout, node.parameters.reshape_shape);
                if (!layout) return std::unexpected(layout.error());
                value = pack(TensorView{std::move(*layout), source.storage});
                break;
            }
            case GraphOp::conv2d: {
                std::optional<TensorView> bias;
                if (node.inputs.size() == 3) bias = input(2);
                value = conv2d(input(0), input(1), node.parameters.convolution, bias);
                break;
            }
            case GraphOp::conv_transpose2d: {
                std::optional<TensorView> bias;
                if(node.inputs.size()==3)bias=input(2);
                value=conv_transpose2d(input(0),input(1),node.parameters.transposed_convolution,bias);
                break;
            }
            case GraphOp::group_norm:
                value=group_norm(input(0),node.parameters.groups,input(1),input(2),node.parameters.epsilon);break;
            case GraphOp::batch_norm:
                value=batch_norm_inference(input(0),input(1),input(2),input(3),input(4),node.parameters.epsilon);break;
            case GraphOp::dropout: {
                auto result=dropout(input(0),node.parameters.dropout_rate,node.parameters.seed,node.parameters.training,
                                    DropoutOptions{default_max_bytes,stop});
                if(!result)return std::unexpected(result.error());
                value=std::move(result->output);break;
            }
            case GraphOp::resize_nearest: value=resize2d_nearest(input(0),node.parameters.resize,default_max_bytes,stop);break;
            case GraphOp::resize_bilinear: value=resize2d_bilinear(input(0),node.parameters.resize,default_max_bytes,stop);break;
            case GraphOp::log_softmax: value=log_softmax(input(0),*node.parameters.axis);break;
            case GraphOp::tensordot: value=tensordot(input(0),input(1),node.parameters.axes_a,node.parameters.axes_b);break;
            case GraphOp::sigmoid: value = activate(input(0), ActivationOp::sigmoid); break;
            case GraphOp::silu: value = activate(input(0), ActivationOp::silu); break;
            case GraphOp::gelu: value = activate(input(0), ActivationOp::gelu); break;
            case GraphOp::tanh: value = activate(input(0), ActivationOp::tanh); break;
            case GraphOp::softmax: value = softmax(input(0), *node.parameters.axis); break;
            case GraphOp::layer_norm: value = layer_norm(input(0), *node.parameters.axis, node.parameters.epsilon); break;
            case GraphOp::rms_norm: value = rms_norm(input(0), *node.parameters.axis, node.parameters.epsilon); break;
            case GraphOp::multihead_attention: {
                MultiheadAttentionOptions options;
                options.causal = node.parameters.causal;
                options.causal_offset = node.parameters.causal_offset;
                options.stop_token = stop;
                if (node.inputs.size() == 4) options.additive_mask = input(3);
                value = multihead_attention(input(0), input(1), input(2), options);
                break;
            }
            }
            if (!value) return std::unexpected(value.error());
            if (value->dtype() != node.dtype || value->shape() != node.shape)
                return detail::fail(ErrorCode::graph, "Graph output differs from declared metadata");
            values[id].emplace(std::move(*value));
        }
        std::vector<Tensor> result;
        result.reserve(outputs.size());
        for (auto id : outputs) {
            auto copy = values[id]->clone();
            if (!copy) return std::unexpected(copy.error());
            result.push_back(std::move(*copy));
        }
        return result;
    });
}

} // namespace cx::tensor
