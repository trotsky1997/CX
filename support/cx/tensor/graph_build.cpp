// SPDX-License-Identifier: Apache-2.0
#include "graph.hpp"
#include "cpu_detail.hpp"
#include <limits>
#include <cmath>

namespace cx::tensor {

Result<NodeId> Graph::input(DType dtype, Shape shape) {
    return detail::guard([&]() -> Result<NodeId> {
        if (nodes_.size() >= max_nodes_ || nodes_.size() > std::numeric_limits<NodeId>::max())
            return detail::fail(ErrorCode::graph, "Graph node capacity exceeded");
        auto layout = contiguous_layout(dtype, shape);
        if (!layout) return std::unexpected(layout.error());
        auto bytes = required_bytes(*layout);
        if (!bytes) return std::unexpected(bytes.error());
        auto id = static_cast<NodeId>(nodes_.size());
        nodes_.push_back({GraphOp::input, {}, dtype, std::move(shape), std::nullopt});
        return id;
    });
}

Result<NodeId> Graph::constant(Tensor value) {
    return detail::guard([&]() -> Result<NodeId> {
        if (nodes_.size() >= max_nodes_ || nodes_.size() > std::numeric_limits<NodeId>::max())
            return detail::fail(ErrorCode::graph, "Graph node capacity exceeded");
        if (auto status = detail::view_status(value.view()); !status)
            return std::unexpected(status.error());
        const auto dtype = value.dtype();
        Shape shape = value.shape();
        auto id = static_cast<NodeId>(nodes_.size());
        nodes_.push_back({GraphOp::constant, {}, dtype, std::move(shape), std::move(value)});
        return id;
    });
}

Result<NodeId> Graph::operation(GraphOp op, std::span<const NodeId> inputs, GraphParameters parameters) {
    return detail::guard([&]() -> Result<NodeId> {
        if (nodes_.size() >= max_nodes_ || nodes_.size() > std::numeric_limits<NodeId>::max())
            return detail::fail(ErrorCode::graph, "Graph node capacity exceeded");
        std::size_t arity = 0;
        switch (op) {
        case GraphOp::add: case GraphOp::sub: case GraphOp::mul:
        case GraphOp::div: case GraphOp::matmul: case GraphOp::tensordot:
            arity = 2;
            break;
        case GraphOp::relu: case GraphOp::sum: case GraphOp::sigmoid:
        case GraphOp::silu: case GraphOp::gelu: case GraphOp::tanh:
        case GraphOp::softmax: case GraphOp::layer_norm: case GraphOp::rms_norm:
        case GraphOp::transpose: case GraphOp::reshape: case GraphOp::mean:
        case GraphOp::max_pool2d: case GraphOp::average_pool2d: case GraphOp::dropout:
        case GraphOp::resize_nearest: case GraphOp::resize_bilinear: case GraphOp::log_softmax:
            arity = 1;
            break;
        case GraphOp::group_norm: arity=3; break;
        case GraphOp::batch_norm: arity=5; break;
        case GraphOp::conv_transpose2d:
        case GraphOp::conv2d:
            if (inputs.size() != 2 && inputs.size() != 3)
                return detail::fail(ErrorCode::graph, "Conv2D requires input, weights and an optional bias");
            arity = inputs.size();
            break;
        case GraphOp::multihead_attention:
            if (inputs.size() != 3 && inputs.size() != 4)
                return detail::fail(ErrorCode::graph, "Attention requires Q, K, V and an optional mask");
            arity = inputs.size();
            break;
        default:
            return detail::fail(ErrorCode::graph, "Unknown graph operation");
        }
        if (inputs.size() != arity)
            return detail::fail(ErrorCode::graph, "Graph operation arity differs");
        for (auto id : inputs)
            if (id >= nodes_.size())
                return detail::fail(ErrorCode::graph, "Graph input must refer to a prior node");
        const auto& a = nodes_[inputs[0]];
        if (a.dtype != DType::f32)
            return detail::fail(ErrorCode::dtype, "Graph operations require f32");
        Shape shape;
        if (op == GraphOp::softmax || op == GraphOp::log_softmax || op == GraphOp::layer_norm || op == GraphOp::rms_norm) {
            if (a.shape.empty())
                return detail::fail(ErrorCode::invalid_shape, "Axis operation requires rank at least one");
            if (!parameters.axis) parameters.axis = a.shape.size() - 1;
            if (*parameters.axis >= a.shape.size())
                return detail::fail(ErrorCode::invalid_shape, "Graph axis outside shape");
            if ((op == GraphOp::layer_norm || op == GraphOp::rms_norm) && (!(parameters.epsilon > 0) || !std::isfinite(parameters.epsilon)))
                return detail::fail(ErrorCode::invalid_shape, "Graph normalization epsilon must be finite and positive");
        }
        if (op == GraphOp::max_pool2d || op == GraphOp::average_pool2d) {
            auto output = pool2d_shape(a.shape, parameters.pooling);
            if (!output) return std::unexpected(output.error());
            shape = std::move(*output);
        } else if (op == GraphOp::conv2d) {
            for (auto id : inputs)
                if (nodes_[id].dtype != DType::f32)
                    return detail::fail(ErrorCode::dtype, "Graph convolution requires f32 inputs");
            auto output = conv2d_shape(a.shape, nodes_[inputs[1]].shape, parameters.convolution);
            if (!output) return std::unexpected(output.error());
            if (arity == 3 && nodes_[inputs[2]].shape != Shape{(*output)[1]})
                return detail::fail(ErrorCode::incompatible_shape, "Graph convolution bias must have shape [O]");
            shape = std::move(*output);
        } else if (op == GraphOp::conv_transpose2d) {
            for(auto id:inputs) if(nodes_[id].dtype!=DType::f32)
                return detail::fail(ErrorCode::dtype,"Graph transposed convolution requires f32 inputs");
            auto output=conv_transpose2d_shape(a.shape,nodes_[inputs[1]].shape,parameters.transposed_convolution);
            if(!output)return std::unexpected(output.error());
            if(arity==3 && nodes_[inputs[2]].shape!=Shape{(*output)[1]})
                return detail::fail(ErrorCode::incompatible_shape,"Transposed convolution bias must have shape [Cout]");
            shape=std::move(*output);
        } else if(op==GraphOp::group_norm || op==GraphOp::batch_norm) {
            if(a.shape.size()<2 || !a.shape[1] || !std::isfinite(parameters.epsilon) || parameters.epsilon<0)
                return detail::fail(ErrorCode::invalid_shape,"Invalid graph normalization shape or epsilon");
            if(op==GraphOp::group_norm && (a.shape.size()!=4 || !parameters.groups || a.shape[1]%parameters.groups))
                return detail::fail(ErrorCode::invalid_shape,"Group normalization requires NCHW and dividing groups");
            for(std::size_t j=1;j<inputs.size();++j)
                if(nodes_[inputs[j]].dtype!=DType::f32 || nodes_[inputs[j]].shape!=Shape{a.shape[1]})
                    return detail::fail(ErrorCode::incompatible_shape,"Normalization parameter must have F32 shape [C]");
            shape=a.shape;
        } else if(op==GraphOp::dropout) {
            if(!std::isfinite(parameters.dropout_rate) || parameters.dropout_rate<0 || parameters.dropout_rate>=1)
                return detail::fail(ErrorCode::invalid_data,"Dropout rate must be in [0,1)");
            shape=a.shape;
        } else if(op==GraphOp::resize_nearest || op==GraphOp::resize_bilinear) {
            auto output=resize2d_shape(a.shape,parameters.resize);
            if(!output)return std::unexpected(output.error());
            shape=std::move(*output);
        } else if(op==GraphOp::tensordot) {
            const auto& b=nodes_[inputs[1]];
            if(b.dtype!=DType::f32 || parameters.axes_a.size()!=parameters.axes_b.size())
                return detail::fail(ErrorCode::incompatible_shape,"Tensordot operands or axis lists differ");
            std::vector<bool> used_a(a.shape.size()),used_b(b.shape.size());
            for(std::size_t j=0;j<parameters.axes_a.size();++j) {
                const auto x=parameters.axes_a[j],y=parameters.axes_b[j];
                if(x>=a.shape.size() || y>=b.shape.size() || used_a[x] || used_b[y])
                    return detail::fail(ErrorCode::invalid_axis,"Tensordot axis is duplicate or outside rank");
                if(a.shape[x]!=b.shape[y])
                    return detail::fail(ErrorCode::incompatible_shape,"Tensordot contracted extents differ");
                used_a[x]=true;used_b[y]=true;
            }
            for(std::size_t j=0;j<a.shape.size();++j)if(!used_a[j])shape.push_back(a.shape[j]);
            for(std::size_t j=0;j<b.shape.size();++j)if(!used_b[j])shape.push_back(b.shape[j]);
        } else if (op == GraphOp::transpose || op == GraphOp::reshape) {
            auto input_layout = contiguous_layout(a.dtype, a.shape);
            if (!input_layout) return std::unexpected(input_layout.error());
            auto transformed = op == GraphOp::transpose
                ? transpose(*input_layout, parameters.permutation)
                : reshape(*input_layout, parameters.reshape_shape);
            if (!transformed) return std::unexpected(transformed.error());
            shape = std::move(transformed->shape);
        } else if (op == GraphOp::sum || op == GraphOp::mean) {
            if (parameters.axis && *parameters.axis >= a.shape.size())
                return detail::fail(ErrorCode::invalid_axis, "Graph reduction axis is outside the rank");
            if (parameters.axis) {
                shape = a.shape;
                if (parameters.keep_dims) shape[*parameters.axis] = 1;
                else shape.erase(shape.begin() + *parameters.axis);
            } else if (parameters.keep_dims) shape.assign(a.shape.size(), 1);
            if (op == GraphOp::mean) {
                auto source_count = elements(a.shape), output_count = elements(shape);
                if (!source_count) return std::unexpected(source_count.error());
                if (!output_count) return std::unexpected(output_count.error());
                const auto width = parameters.axis ? a.shape[*parameters.axis] : *source_count;
                if (!width && *output_count)
                    return detail::fail(ErrorCode::invalid_shape, "Graph mean has an empty reduction group");
            }
        } else if (op == GraphOp::multihead_attention) {
            for (auto id : inputs)
                if (nodes_[id].dtype != DType::f32)
                    return detail::fail(ErrorCode::dtype, "Graph operations require f32");
            const auto& q = a.shape;
            const auto& k = nodes_[inputs[1]].shape;
            const auto& v = nodes_[inputs[2]].shape;
            if (q.size() != 4 || k.size() != 4 || v.size() != 4)
                return detail::fail(ErrorCode::invalid_shape, "Multihead attention requires rank four");
            if (!q[1] || !k[1] || !q[3] || q[1] % k[1])
                return detail::fail(ErrorCode::invalid_shape, "Invalid attention heads or depth");
            if (k[0] != q[0] || v[0] != q[0] || v[1] != k[1] || v[2] != k[2] || k[3] != q[3])
                return detail::fail(ErrorCode::incompatible_shape, "Incompatible attention dimensions");
            if (parameters.causal && q[2] && parameters.causal_offset >
                std::numeric_limits<std::size_t>::max() - (q[2] - 1))
                return detail::fail(ErrorCode::overflow, "Causal query position overflows");
            if (arity == 4) {
                const Shape scores{q[0], q[1], q[2], k[2]};
                auto mask_shape = broadcast_shape(scores, nodes_[inputs[3]].shape);
                if (!mask_shape || *mask_shape != scores)
                    return detail::fail(ErrorCode::incompatible_shape, "Attention mask cannot broadcast to scores");
            }
            shape = {q[0], q[1], q[2], v[3]};
        } else if (arity == 1) {
            shape = a.shape;
        } else {
            const auto& b = nodes_[inputs[1]];
            if (b.dtype != DType::f32)
                return detail::fail(ErrorCode::dtype, "Graph operations require f32");
            if (op == GraphOp::matmul) {
                if (a.shape.size() < 2 || b.shape.size() < 2)
                    return detail::fail(ErrorCode::invalid_shape, "Matmul graph inputs require rank at least two");
                if (a.shape.back() != b.shape[b.shape.size() - 2])
                    return detail::fail(ErrorCode::incompatible_shape, "Matmul graph inner dimensions differ");
                Shape ab(a.shape.begin(), a.shape.end() - 2), bb(b.shape.begin(), b.shape.end() - 2);
                auto batch = broadcast_shape(ab, bb);
                if (!batch) return std::unexpected(batch.error());
                shape = std::move(*batch);
                shape.push_back(a.shape[a.shape.size() - 2]);
                shape.push_back(b.shape.back());
            } else {
                auto output = broadcast_shape(a.shape, b.shape);
                if (!output) return std::unexpected(output.error());
                shape = std::move(*output);
            }
        }
        auto layout = contiguous_layout(DType::f32, shape);
        if (!layout) return std::unexpected(layout.error());
        auto id = static_cast<NodeId>(nodes_.size());
        nodes_.push_back({op, std::vector<NodeId>(inputs.begin(), inputs.end()), DType::f32,
                          std::move(shape), std::nullopt, parameters});
        return id;
    });
}

} // namespace cx::tensor
