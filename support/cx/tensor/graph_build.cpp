#include "pixel_shuffle.hpp"
#include "adaptive_pool.hpp"
#include "rope.hpp"
// SPDX-License-Identifier: Apache-2.0
#include "graph.hpp"
#include "cpu_detail.hpp"
#include <utility>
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
        case GraphOp::cosine_similarity: case GraphOp::dot: case GraphOp::l2_distance: case GraphOp::l1_distance: case GraphOp::mean_squared_error: case GraphOp::mean_huber_loss: case GraphOp::mean_bce_with_logits: case GraphOp::mean_absolute_error:
        case GraphOp::eq: case GraphOp::ne: case GraphOp::lt:
        case GraphOp::le: case GraphOp::gt: case GraphOp::ge:
        case GraphOp::add: case GraphOp::sub: case GraphOp::mul:
        case GraphOp::div: case GraphOp::slice_assign: case GraphOp::scatter_add: case GraphOp::scatter_mean: case GraphOp::scatter_sum: case GraphOp::masked_sequence_cross_entropy: case GraphOp::rms_norm_affine: case GraphOp::maximum: case GraphOp::minimum: case GraphOp::matmul: case GraphOp::tensordot:
            arity = 2;
            break;
        case GraphOp::isfinite: case GraphOp::isnan: case GraphOp::l2_norm: case GraphOp::sort_values: case GraphOp::top_k_values:
        case GraphOp::relu: case GraphOp::abs: case GraphOp::clamp: case GraphOp::neg: case GraphOp::exp: case GraphOp::expm1: case GraphOp::sqrt: case GraphOp::log: case GraphOp::log1p: case GraphOp::sum: case GraphOp::sigmoid:
        case GraphOp::silu: case GraphOp::gelu: case GraphOp::tanh:
        case GraphOp::softmax: case GraphOp::layer_norm: case GraphOp::rms_norm:
        case GraphOp::pixel_shuffle: case GraphOp::pixel_unshuffle: case GraphOp::rope: case GraphOp::label_smoothed_cross_entropy: case GraphOp::embedding: case GraphOp::negative_log_likelihood: case GraphOp::cross_entropy:
        case GraphOp::transpose: case GraphOp::reshape: case GraphOp::slice: case GraphOp::tile: case GraphOp::repeat_interleave: case GraphOp::broadcast_to: case GraphOp::index_select: case GraphOp::gather: case GraphOp::mean: case GraphOp::reduce_max: case GraphOp::reduce_min:
        case GraphOp::max_pool2d: case GraphOp::average_pool2d: case GraphOp::average_adaptive_pool2d: case GraphOp::max_adaptive_pool2d: case GraphOp::dropout: case GraphOp::pad:
        case GraphOp::resize_nearest: case GraphOp::resize_bilinear: case GraphOp::log_softmax:
            arity = 1;
            break;
        case GraphOp::concatenate:
        case GraphOp::stack:
            if (inputs.empty()) return detail::fail(ErrorCode::graph, "Graph join requires at least one input");
            arity = inputs.size();
            break;
        case GraphOp::group_norm: case GraphOp::layer_norm_affine: case GraphOp::where: case GraphOp::masked_mean_squared_error: case GraphOp::masked_huber_loss: arity=3; break;
        case GraphOp::batch_norm: arity=5; break;
        case GraphOp::lstm_hidden: case GraphOp::lstm_cell_state:
            if (inputs.size() < 5 || inputs.size() > 7)
                return detail::fail(ErrorCode::graph, "LSTM requires input, hidden, cell, input/recurrent weights and optional biases");
            arity = inputs.size();
            break;
        case GraphOp::gru_cell:
            if (inputs.size() < 4 || inputs.size() > 6)
                return detail::fail(ErrorCode::graph, "GRU requires input, hidden, input/recurrent weights and optional biases");
            arity = inputs.size();
            break;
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
        if (op != GraphOp::where && a.dtype != DType::f32)
            return detail::fail(ErrorCode::dtype, "Graph operations require f32");
        Shape shape;
        if (op == GraphOp::softmax || op == GraphOp::log_softmax || op == GraphOp::layer_norm || op == GraphOp::rms_norm || op == GraphOp::layer_norm_affine || op == GraphOp::rms_norm_affine) {
            if (a.shape.empty())
                return detail::fail(ErrorCode::invalid_shape, "Axis operation requires rank at least one");
            if (!parameters.axis) parameters.axis = a.shape.size() - 1;
            if (*parameters.axis >= a.shape.size())
                return detail::fail(ErrorCode::invalid_shape, "Graph axis outside shape");
            if ((op == GraphOp::layer_norm || op == GraphOp::rms_norm || op == GraphOp::layer_norm_affine || op == GraphOp::rms_norm_affine) && (!(parameters.epsilon > 0) || !std::isfinite(parameters.epsilon)))
                return detail::fail(ErrorCode::invalid_shape, "Graph normalization epsilon must be finite and positive");
        }
        if (op == GraphOp::layer_norm_affine || op == GraphOp::rms_norm_affine) {
            const auto axis = *parameters.axis;
            const auto& scale = nodes_[inputs[1]];
            if (scale.dtype != DType::f32)
                return detail::fail(ErrorCode::dtype, "Normalization scale must have dtype F32");
            if (scale.shape != Shape{a.shape[axis]})
                return detail::fail(ErrorCode::incompatible_shape, "Normalization scale shape differs");
            if (op == GraphOp::layer_norm_affine) {
                const auto& bias = nodes_[inputs[2]];
                if (bias.dtype != DType::f32)
                    return detail::fail(ErrorCode::dtype, "Normalization bias must have dtype F32");
                if (bias.shape != scale.shape)
                    return detail::fail(ErrorCode::incompatible_shape, "Normalization bias shape differs");
            }
            shape = a.shape;
        } else if (op == GraphOp::cross_entropy) {
            if (a.shape.size() != 2 || !a.shape[1] || parameters.cross_entropy_labels.size() != a.shape[0])
                return detail::fail(ErrorCode::invalid_shape, "Cross entropy requires [rows, classes] and one label per row");
            if (parameters.axis || parameters.keep_dims || parameters.label_smoothing != 0)
                return detail::fail(ErrorCode::invalid_data, "Cross entropy uses rank-two logits without axis, keep_dims or smoothing");
            for (auto label : parameters.cross_entropy_labels)
                if ((!parameters.ignored_class_id || label != *parameters.ignored_class_id) && label >= a.shape[1])
                    return detail::fail(ErrorCode::index, "Cross entropy label is outside classes");
            shape = {};
        } else if (op == GraphOp::negative_log_likelihood) {
            if (a.shape.size() != 2)
                return detail::fail(ErrorCode::invalid_shape, "Negative log likelihood input must have rank two");
            if (parameters.nll_labels.size() != a.shape[0])
                return detail::fail(ErrorCode::invalid_shape, "Label count must equal the number of rows");
            for (auto label : parameters.nll_labels)
                if ((!parameters.ignored_class_id || label != *parameters.ignored_class_id) && label >= a.shape[1])
                    return detail::fail(ErrorCode::index, "Label ID is outside the class dimension");
            shape = {};
        } else if (op == GraphOp::masked_sequence_cross_entropy) {
            const auto& mask = nodes_[inputs[1]];
            if (a.shape.size() != 3 || !a.shape[2])
                return detail::fail(ErrorCode::invalid_shape, "Sequence logits require [batch,time,classes]");
            if (mask.dtype != DType::u8)
                return detail::fail(ErrorCode::dtype, "Sequence mask requires U8");
            const Shape expected{a.shape[0], a.shape[1]};
            if (mask.shape != expected)
                return detail::fail(ErrorCode::incompatible_shape, "Sequence mask shape differs");
            auto rows = elements(expected);
            if (!rows) return std::unexpected(rows.error());
            if (*rows != parameters.sequence_labels.size())
                return detail::fail(ErrorCode::incompatible_shape, "Sequence labels or mask shape differs");
            // Label bounds are only meaningful on runtime-included positions.
            shape = {};
        } else if (op == GraphOp::lstm_hidden || op == GraphOp::lstm_cell_state) {
            const auto& hidden = nodes_[inputs[1]];
            const auto& cell = nodes_[inputs[2]];
            const auto& wi = nodes_[inputs[3]];
            const auto& wh = nodes_[inputs[4]];
            if (parameters.lstm_recurrent_bias_only && inputs.size() != 6)
                return detail::fail(ErrorCode::invalid_data, "LSTM recurrent bias only requires six inputs");
            if (a.shape.size() != 2 || hidden.shape.size() != 2 ||
                wi.shape.size() != 2 || wh.shape.size() != 2)
                return detail::fail(ErrorCode::invalid_shape, "recurrent tensors must have rank two");
            const auto batch = a.shape[0], in = a.shape[1], h = hidden.shape[1];
            if (!batch || !in || !h || hidden.shape[0] != batch)
                return detail::fail(ErrorCode::invalid_shape, "batch and feature dimensions must be positive and batch sizes must match");
            if (h > std::numeric_limits<std::size_t>::max() / 4)
                return detail::fail(ErrorCode::overflow, "gate dimension overflows size_t");
            for (auto id : inputs)
                if (nodes_[id].dtype != DType::f32)
                    return detail::fail(ErrorCode::dtype, "LSTM operands must have dtype F32");
            const auto rows = 4 * h;
            if (cell.shape != hidden.shape)
                return detail::fail(ErrorCode::incompatible_shape, "LSTM previous cell shape differs");
            if (wi.shape != Shape{rows, in} || wh.shape != Shape{rows, h})
                return detail::fail(ErrorCode::incompatible_shape, "LSTM weight shapes differ");
            for (std::size_t i = 5; i < inputs.size(); ++i)
                if (nodes_[inputs[i]].shape != Shape{rows})
                    return detail::fail(ErrorCode::incompatible_shape, "LSTM bias must have shape [gate_rows]");
            shape = hidden.shape;
        } else if (op == GraphOp::gru_cell) {
            const auto& hidden = nodes_[inputs[1]];
            const auto& wi = nodes_[inputs[2]];
            const auto& wh = nodes_[inputs[3]];
            if (parameters.gru_recurrent_bias_only && inputs.size() != 5)
                return detail::fail(ErrorCode::invalid_data, "GRU recurrent bias only requires five inputs");
            if (a.shape.size() != 2 || hidden.shape.size() != 2 ||
                wi.shape.size() != 2 || wh.shape.size() != 2)
                return detail::fail(ErrorCode::invalid_shape, "recurrent tensors must have rank two");
            const auto batch = a.shape[0], in = a.shape[1], h = hidden.shape[1];
            if (!batch || !in || !h || hidden.shape[0] != batch)
                return detail::fail(ErrorCode::invalid_shape, "batch and feature dimensions must be positive and batch sizes must match");
            if (h > std::numeric_limits<std::size_t>::max() / 3)
                return detail::fail(ErrorCode::overflow, "gate dimension overflows size_t");
            for (auto id : inputs)
                if (nodes_[id].dtype != DType::f32)
                    return detail::fail(ErrorCode::dtype, "GRU operands must have dtype F32");
            const auto rows = 3 * h;
            if (wi.shape != Shape{rows, in} || wh.shape != Shape{rows, h})
                return detail::fail(ErrorCode::incompatible_shape, "GRU weight shapes differ");
            for (std::size_t i = 4; i < inputs.size(); ++i)
                if (nodes_[inputs[i]].shape != Shape{rows})
                    return detail::fail(ErrorCode::incompatible_shape, "GRU bias must have shape [gate_rows]");
            shape = hidden.shape;
        } else if (op == GraphOp::clamp) {
            if (!parameters.clamp_min || !parameters.clamp_max)
                return detail::fail(ErrorCode::invalid_data, "Clamp requires explicit minimum and maximum");
            if (!std::isfinite(*parameters.clamp_min) || !std::isfinite(*parameters.clamp_max) ||
                *parameters.clamp_min > *parameters.clamp_max)
                return detail::fail(ErrorCode::invalid_data, "Clamp bounds must be finite and ordered");
            shape = a.shape;
        } else if (op == GraphOp::label_smoothed_cross_entropy) {
            if (a.shape.empty())
                return detail::fail(ErrorCode::invalid_shape, "Invalid cross entropy class axis");
            if (!parameters.axis) parameters.axis = a.shape.size() - 1;
            const auto axis = *parameters.axis;
            if (axis >= a.shape.size() || !a.shape[axis])
                return detail::fail(ErrorCode::invalid_shape, "Invalid cross entropy class axis");
            if (!std::isfinite(parameters.label_smoothing) || parameters.label_smoothing < 0 || parameters.label_smoothing > 1)
                return detail::fail(ErrorCode::invalid_data, "Smoothing must be in [0,1]");
            Shape outer = a.shape;
            outer.erase(outer.begin() + axis);
            auto rows = elements(outer);
            if (!rows) return std::unexpected(rows.error());
            if (*rows != parameters.class_targets.size())
                return detail::fail(ErrorCode::invalid_shape, "Cross entropy requires one target per row");
            for (const auto& target : parameters.class_targets)
                if (target && target != parameters.ignored_class_id && *target >= a.shape[axis])
                    return detail::fail(ErrorCode::index, "Cross entropy target is outside classes");
            shape = {};
        } else if (op == GraphOp::masked_mean_squared_error || op == GraphOp::masked_huber_loss) {
            const auto& target = nodes_[inputs[1]];
            const auto& mask = nodes_[inputs[2]];
            if (target.dtype != DType::f32 || mask.dtype != DType::u8)
                return detail::fail(ErrorCode::dtype, op == GraphOp::masked_mean_squared_error
                    ? "Graph masked MSE requires two f32 operands and a u8 mask"
                    : "Graph masked Huber requires two f32 operands and a u8 mask");
            if (a.shape != target.shape || a.shape != mask.shape)
                return detail::fail(ErrorCode::bounds, op == GraphOp::masked_mean_squared_error
                    ? "Graph masked MSE requires equal operand and mask shapes"
                    : "Graph masked Huber requires equal operand and mask shapes");
            if (op == GraphOp::masked_huber_loss &&
                (!std::isfinite(parameters.huber_delta) || parameters.huber_delta <= 0))
                return detail::fail(ErrorCode::bounds, "Huber delta must be finite and strictly positive");
            shape = {};
        } else if (op == GraphOp::where) {
            const auto& when_true = nodes_[inputs[1]];
            const auto& when_false = nodes_[inputs[2]];
            if (a.dtype != DType::u8 || when_true.dtype != DType::f32 || when_false.dtype != DType::f32)
                return detail::fail(ErrorCode::dtype, "Graph where requires u8 mask and f32 branches");
            auto output = broadcast_shape(a.shape, when_true.shape);
            if (!output) return std::unexpected(output.error());
            output = broadcast_shape(*output, when_false.shape);
            if (!output) return std::unexpected(output.error());
            shape = std::move(*output);
        } else if (op == GraphOp::slice_assign) {
            if (!parameters.axis || *parameters.axis >= a.shape.size())
                return detail::fail(ErrorCode::invalid_axis, "Graph slice_assign requires a valid explicit axis");
            if (!parameters.slice_step)
                return detail::fail(ErrorCode::invalid_shape, "Graph slice_assign step must be positive");
            const auto axis = *parameters.axis;
            if (parameters.slice_first > parameters.slice_last || parameters.slice_last > a.shape[axis])
                return detail::fail(ErrorCode::bounds, "Graph slice_assign range is outside input");
            auto expected = a.shape;
            const auto length = parameters.slice_last - parameters.slice_first;
            expected[axis] = length / parameters.slice_step + (length % parameters.slice_step != 0);
            const auto& values = nodes_[inputs[1]];
            if (values.dtype != DType::f32)
                return detail::fail(ErrorCode::dtype, "Graph slice_assign requires f32 values");
            if (values.shape != expected)
                return detail::fail(ErrorCode::incompatible_shape, "Graph slice_assign values shape differs");
            shape = a.shape;
        } else if (op == GraphOp::scatter_add || op == GraphOp::scatter_mean || op == GraphOp::scatter_sum) {
            const bool mean = op == GraphOp::scatter_mean, sum = op == GraphOp::scatter_sum;
            if (!parameters.axis || *parameters.axis >= a.shape.size())
                return detail::fail(ErrorCode::invalid_axis, mean
                    ? "Graph scatter_mean requires a valid explicit axis" : sum
                    ? "Graph scatter_sum requires a valid explicit axis" : "Graph scatter_add requires a valid explicit axis");
            const auto axis = *parameters.axis;
            const auto& updates = nodes_[inputs[1]];
            if (updates.dtype != DType::f32)
                return detail::fail(ErrorCode::dtype, mean ? "Graph scatter_mean requires f32 updates" : sum
                    ? "Graph scatter_sum requires f32 updates" : "Graph scatter_add requires f32 updates");
            auto expected = a.shape;
            expected[axis] = parameters.selected_indices.size();
            if (updates.shape != expected)
                return detail::fail(ErrorCode::incompatible_shape, mean ? "Graph scatter_mean updates shape differs" : sum
                    ? "Graph scatter_sum updates shape differs" : "Graph scatter_add updates shape differs");
            for (auto index : parameters.selected_indices)
                if (index < 0 || std::cmp_greater_equal(index, a.shape[axis]))
                    return detail::fail(ErrorCode::index, mean ? "Graph scatter_mean index outside axis extent" : sum
                    ? "Graph scatter_sum index outside axis extent" : "Graph scatter_add index outside axis extent");
            shape = a.shape;
        } else if (op == GraphOp::embedding) {
            if (a.shape.size() != 2)
                return detail::fail(ErrorCode::invalid_shape, "Embedding table must have rank two");
            if (parameters.embedding_indices_shape.size() >= max_rank)
                return detail::fail(ErrorCode::invalid_shape, "Embedding index rank exceeds output rank limit");
            auto count = elements(parameters.embedding_indices_shape);
            if (!count) return std::unexpected(count.error());
            if (*count != parameters.selected_indices.size())
                return detail::fail(ErrorCode::invalid_shape, "Embedding index count does not match index shape");
            const auto valid = [&](std::int64_t index) { return index >= 0 && std::cmp_less(index, a.shape[0]); };
            if (parameters.embedding_padding_idx && !valid(*parameters.embedding_padding_idx))
                return detail::fail(ErrorCode::index, "padding index is outside the embedding table");
            for (auto index : parameters.selected_indices)
                if (!valid(index))
                    return detail::fail(ErrorCode::index, "token index is outside the embedding table");
            shape = parameters.embedding_indices_shape;
            shape.push_back(a.shape[1]);
            auto out = elements(shape);
            if (!out) return std::unexpected(out.error());
        } else if (op == GraphOp::gather) {
            if (!parameters.axis || *parameters.axis >= a.shape.size())
                return detail::fail(ErrorCode::invalid_axis, "Graph gather requires a valid explicit axis");
            const auto axis = *parameters.axis;
            shape = parameters.gather_indices_shape;
            if (shape.size() != a.shape.size())
                return detail::fail(ErrorCode::incompatible_shape, "Graph gather indices rank differs");
            auto count = elements(shape);
            if (!count) return std::unexpected(count.error());
            if (*count != parameters.selected_indices.size())
                return detail::fail(ErrorCode::invalid_data, "Graph gather index count differs from shape");
            for (std::size_t d = 0; d < shape.size(); ++d)
                if (d != axis && shape[d] > a.shape[d])
                    return detail::fail(ErrorCode::incompatible_shape, "Graph gather extent exceeds input");
            for (auto index : parameters.selected_indices)
                if (index < 0 || std::cmp_greater_equal(index, a.shape[axis]))
                    return detail::fail(ErrorCode::index, "Graph gather index outside axis extent");
        } else if (op == GraphOp::index_select) {
            if (!parameters.axis || *parameters.axis >= a.shape.size())
                return detail::fail(ErrorCode::invalid_axis, "Graph index selection requires a valid axis");
            const auto axis = *parameters.axis;
            for (auto index : parameters.selected_indices)
                if (index < 0 || std::cmp_greater_equal(index, a.shape[axis]))
                    return detail::fail(ErrorCode::index, "Graph index selection outside axis extent");
            shape = a.shape;
            shape[axis] = parameters.selected_indices.size();
        } else if (op == GraphOp::broadcast_to) {
            auto target = broadcast_shape(a.shape, parameters.broadcast_target);
            if (!target) return std::unexpected(target.error());
            if (*target != parameters.broadcast_target)
                return detail::fail(ErrorCode::incompatible_shape, "Graph broadcast cannot reduce input dimensions");
            shape = std::move(*target);
        } else if (op == GraphOp::repeat_interleave) {
            if (!parameters.axis || *parameters.axis >= a.shape.size())
                return detail::fail(ErrorCode::invalid_axis, "Graph repeat requires a valid explicit axis");
            const auto axis = *parameters.axis;
            if (parameters.repeat_counts.size() != a.shape[axis])
                return detail::fail(ErrorCode::incompatible_shape, "Graph repeat counts must match input axis extent");
            std::size_t total = 0;
            for (auto count : parameters.repeat_counts) {
                if (count > (std::numeric_limits<std::size_t>::max)() - total)
                    return detail::fail(ErrorCode::overflow, "Graph repeat axis extent overflows");
                total += count;
            }
            shape = a.shape;
            shape[axis] = total;
        } else if (op == GraphOp::tile) {
            if (parameters.tile_repetitions.size() != a.shape.size())
                return detail::fail(ErrorCode::invalid_shape, "Graph tile repetitions must match input rank");
            shape = a.shape;
            for (std::size_t d = 0; d < shape.size(); ++d) {
                const auto reps = parameters.tile_repetitions[d];
                if (reps && shape[d] > (std::numeric_limits<std::size_t>::max)() / reps)
                    return detail::fail(ErrorCode::overflow, "Graph tiled extent overflows");
                shape[d] *= reps;
            }
        } else if (op == GraphOp::pad) {
            const auto rank = a.shape.size();
            if (parameters.padding_before.size() != rank || parameters.padding_after.size() != rank)
                return detail::fail(ErrorCode::invalid_shape, "Graph padding dimensions differ from input rank");
            shape = a.shape;
            for (std::size_t d = 0; d < rank; ++d) {
                const auto before = parameters.padding_before[d], after = parameters.padding_after[d];
                const auto limit = (std::numeric_limits<std::size_t>::max)();
                if (before > limit - shape[d] || after > limit - shape[d] - before)
                    return detail::fail(ErrorCode::overflow, "Graph padded extent overflows");
                shape[d] += before + after;
            }
        } else if (op == GraphOp::stack) {
            if (!parameters.axis || *parameters.axis > a.shape.size())
                return detail::fail(ErrorCode::invalid_axis, "Graph stack requires an explicit insertion axis");
            if (a.shape.size() >= max_rank)
                return detail::fail(ErrorCode::invalid_shape, "Graph stack output rank exceeds maximum");
            for (auto id : inputs) {
                const auto& input = nodes_[id];
                if (input.dtype != DType::f32)
                    return detail::fail(ErrorCode::dtype, "Graph stack requires f32 inputs");
                if (input.shape != a.shape)
                    return detail::fail(ErrorCode::incompatible_shape, "Graph stack input shapes differ");
            }
            shape = a.shape;
            shape.insert(shape.begin() + *parameters.axis, inputs.size());
        } else if (op == GraphOp::concatenate) {
            if (!parameters.axis || *parameters.axis >= a.shape.size())
                return detail::fail(ErrorCode::invalid_axis, "Graph concatenate requires an explicit valid axis");
            const auto axis = *parameters.axis;
            shape = a.shape;
            shape[axis] = 0;
            for (auto id : inputs) {
                const auto& input = nodes_[id];
                if (input.dtype != DType::f32)
                    return detail::fail(ErrorCode::dtype, "Graph concatenate requires f32 inputs");
                if (input.shape.size() != shape.size())
                    return detail::fail(ErrorCode::incompatible_shape, "Graph concatenate input ranks differ");
                for (std::size_t d = 0; d < shape.size(); ++d)
                    if (d != axis && input.shape[d] != shape[d])
                        return detail::fail(ErrorCode::incompatible_shape, "Graph concatenate non-axis extents differ");
                if (input.shape[axis] > (std::numeric_limits<std::size_t>::max)() - shape[axis])
                    return detail::fail(ErrorCode::overflow, "Graph concatenate axis extent overflows");
                shape[axis] += input.shape[axis];
            }
        } else if (op == GraphOp::max_pool2d || op == GraphOp::average_pool2d) {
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
        } else if (op == GraphOp::slice) {
            if (!parameters.axis || *parameters.axis >= a.shape.size())
                return detail::fail(ErrorCode::invalid_axis, "Graph slice requires a valid explicit axis");
            if (!parameters.slice_step)
                return detail::fail(ErrorCode::invalid_shape, "Graph slice step must be positive");
            const auto axis = *parameters.axis;
            if (parameters.slice_first > parameters.slice_last || parameters.slice_last > a.shape[axis])
                return detail::fail(ErrorCode::bounds, "Graph slice range is outside input");
            shape = a.shape;
            const auto length = parameters.slice_last - parameters.slice_first;
            shape[axis] = length / parameters.slice_step + (length % parameters.slice_step != 0);
            auto count = elements(shape);
            if (!count) return std::unexpected(count.error());
            if (*count != 0) {
                auto layout = contiguous_layout(a.dtype, a.shape);
                if (!layout) return std::unexpected(layout.error());
                auto sliced = slice(*layout, axis, parameters.slice_first,
                                    parameters.slice_last, parameters.slice_step);
                if (!sliced) return std::unexpected(sliced.error());
            }
        } else if (op == GraphOp::average_adaptive_pool2d || op == GraphOp::max_adaptive_pool2d) {
            auto pooled = adaptive_pool2d_shape(a.shape, parameters.adaptive_output_height,
                parameters.adaptive_output_width);
            if (!pooled) return std::unexpected(pooled.error());
            shape = std::move(*pooled);
        } else if (op == GraphOp::rope) {
            auto valid = validate_rope_shape(a.shape, parameters.rotary_dimension,
                parameters.rotary_position_offset, parameters.rotary_theta);
            if (!valid) return std::unexpected(valid.error());
            shape = a.shape;
        } else if (op == GraphOp::pixel_shuffle || op == GraphOp::pixel_unshuffle) {
            auto transformed = op == GraphOp::pixel_shuffle
                ? pixel_shuffle_shape(a.shape, parameters.pixel_scale)
                : pixel_unshuffle_shape(a.shape, parameters.pixel_scale);
            if (!transformed) return std::unexpected(transformed.error());
            shape = std::move(*transformed);
        } else if (op == GraphOp::transpose || op == GraphOp::reshape) {
            auto input_layout = contiguous_layout(a.dtype, a.shape);
            if (!input_layout) return std::unexpected(input_layout.error());
            auto transformed = op == GraphOp::transpose
                ? transpose(*input_layout, parameters.permutation)
                : reshape(*input_layout, parameters.reshape_shape);
            if (!transformed) return std::unexpected(transformed.error());
            shape = std::move(transformed->shape);
        } else if (op == GraphOp::sort_values || op == GraphOp::top_k_values) {
            if (a.shape.empty()) return detail::fail(ErrorCode::invalid_axis, op == GraphOp::sort_values
                ? "Scalar tensor has no valid sort axis" : "Scalar tensor has no valid top-k axis");
            if (!parameters.axis) parameters.axis = a.shape.size() - 1;
            if (*parameters.axis >= a.shape.size())
                return detail::fail(ErrorCode::invalid_axis, op == GraphOp::sort_values
                    ? "Sort axis is outside the tensor rank" : "Top-k axis is outside the tensor rank");
            shape = a.shape;
            if (op == GraphOp::top_k_values) {
                if (!parameters.top_k_count)
                    return detail::fail(ErrorCode::invalid_shape, "Graph top_k_values requires an explicit count");
                if (*parameters.top_k_count > shape[*parameters.axis])
                    return detail::fail(ErrorCode::bounds, "Top-k exceeds the axis extent");
                shape[*parameters.axis] = *parameters.top_k_count;
            }
        } else if (op == GraphOp::l2_norm) {
            if (a.shape.empty())
                return detail::fail(ErrorCode::invalid_axis, "Scalar tensor has no valid norm axis");
            if (!parameters.axis) parameters.axis = a.shape.size() - 1;
            if (*parameters.axis >= a.shape.size())
                return detail::fail(ErrorCode::invalid_axis, "Norm axis is outside the tensor rank");
            shape = a.shape;
            if (parameters.keep_dims) shape[*parameters.axis] = 1;
            else shape.erase(shape.begin() + *parameters.axis);
        } else if (op == GraphOp::sum || op == GraphOp::mean || op == GraphOp::reduce_max || op == GraphOp::reduce_min) {
            if (parameters.axis && *parameters.axis >= a.shape.size())
                return detail::fail(ErrorCode::invalid_axis, "Graph reduction axis is outside the rank");
            if (parameters.axis) {
                shape = a.shape;
                if (parameters.keep_dims) shape[*parameters.axis] = 1;
                else shape.erase(shape.begin() + *parameters.axis);
            } else if (parameters.keep_dims) shape.assign(a.shape.size(), 1);
            if (op != GraphOp::sum) {
                auto source_count = elements(a.shape), output_count = elements(shape);
                if (!source_count) return std::unexpected(source_count.error());
                if (!output_count) return std::unexpected(output_count.error());
                const auto width = parameters.axis ? a.shape[*parameters.axis] : *source_count;
                if (!width && *output_count)
                    return detail::fail(ErrorCode::invalid_shape, "Graph non-sum reduction has an empty group");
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
            if (op == GraphOp::mean_squared_error || op == GraphOp::mean_huber_loss ||
                op == GraphOp::mean_bce_with_logits || op == GraphOp::mean_absolute_error) {
                if (a.shape != b.shape)
                    return detail::fail(ErrorCode::incompatible_shape, op == GraphOp::mean_squared_error
                        ? "MSE input shapes differ" : "Loss input shapes differ");
                auto count = elements(a.shape);
                if (!count) return std::unexpected(count.error());
                if (!*count) return detail::fail(ErrorCode::invalid_shape, op == GraphOp::mean_squared_error
                    ? "MSE input is empty" : "Mean loss input is empty");
                if (op == GraphOp::mean_huber_loss &&
                    (!std::isfinite(parameters.huber_delta) || parameters.huber_delta <= 0))
                    return detail::fail(ErrorCode::invalid_data, "Huber delta must be finite and positive");
                shape = {};
            } else if (op == GraphOp::cosine_similarity || op == GraphOp::dot ||
                op == GraphOp::l2_distance || op == GraphOp::l1_distance) {
                auto output = broadcast_shape(a.shape, b.shape);
                if (!output) return std::unexpected(output.error());
                if (output->empty())
                    return detail::fail(ErrorCode::invalid_axis, op == GraphOp::dot
                        ? "Scalar tensors have no valid dot axis" : (op == GraphOp::l2_distance || op == GraphOp::l1_distance)
                            ? "Scalar tensors have no valid distance axis" : "Scalar tensors have no valid cosine axis");
                if (!parameters.axis) parameters.axis = output->size() - 1;
                if (*parameters.axis >= output->size())
                    return detail::fail(ErrorCode::invalid_axis, op == GraphOp::dot
                        ? "Dot axis is outside the broadcast rank" : (op == GraphOp::l2_distance || op == GraphOp::l1_distance)
                            ? "Distance axis is outside the broadcast rank" : "Cosine axis is outside the broadcast rank");
                shape = std::move(*output);
                if (parameters.keep_dims) shape[*parameters.axis] = 1;
                else shape.erase(shape.begin() + *parameters.axis);
            } else if (op == GraphOp::matmul) {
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
        const auto dtype = (op == GraphOp::eq || op == GraphOp::ne ||
            op == GraphOp::lt || op == GraphOp::le ||
            op == GraphOp::gt || op == GraphOp::ge ||
            op == GraphOp::isfinite || op == GraphOp::isnan) ? DType::u8 : DType::f32;
        auto layout = contiguous_layout(dtype, shape);
        if (!layout) return std::unexpected(layout.error());
        auto id = static_cast<NodeId>(nodes_.size());
        nodes_.push_back({op, std::vector<NodeId>(inputs.begin(), inputs.end()), dtype,
                          std::move(shape), std::nullopt, parameters});
        return id;
    });
}

Result<NodeId> Graph::gated_feed_forward(NodeId input, NodeId gate, NodeId up, NodeId down,
                                         GatedFeedForwardOp activation) {
    return detail::guard([&]() -> Result<NodeId> {
        if (activation != GatedFeedForwardOp::swiglu && activation != GatedFeedForwardOp::geglu)
            return detail::fail(ErrorCode::invalid_data, "Invalid gated activation");
        for (const auto id : {input, gate, up, down}) {
            if (id >= nodes_.size())
                return detail::fail(ErrorCode::graph, "Invalid gated feed-forward node");
            if (nodes_[id].dtype != DType::f32)
                return detail::fail(ErrorCode::dtype, "Gated feed-forward requires F32");
        }
        const auto& x = nodes_[input].shape;
        const auto& g = nodes_[gate].shape;
        const auto& u = nodes_[up].shape;
        const auto& d = nodes_[down].shape;
        if (x.size() < 2 || g.size() != 2 || u.size() != 2 || d.size() != 2)
            return detail::fail(ErrorCode::invalid_shape, "Invalid gated feed-forward rank");
        for (auto dim : x)
            if (!dim) return detail::fail(ErrorCode::invalid_shape, "Empty input dimension");
        const auto hidden = x.back(), intermediate = g[1];
        if (!intermediate || g[0] != hidden || u != g ||
            d[0] != intermediate || d[1] != hidden)
            return detail::fail(ErrorCode::incompatible_shape, "Incompatible gated feed-forward shapes");
        const auto before = nodes_.size();
        auto append = [&]() -> Result<NodeId> {
            const NodeId gate_args[]{input, gate}, up_args[]{input, up};
            auto gated = operation(GraphOp::matmul, gate_args);
            if (!gated) return std::unexpected(gated.error());
            auto upper = operation(GraphOp::matmul, up_args);
            if (!upper) return std::unexpected(upper.error());
            const NodeId unary[]{*gated};
            auto act = operation(activation == GatedFeedForwardOp::swiglu ? GraphOp::silu : GraphOp::gelu, unary);
            if (!act) return std::unexpected(act.error());
            const NodeId product_args[]{*act, *upper};
            auto product = operation(GraphOp::mul, product_args);
            if (!product) return std::unexpected(product.error());
            const NodeId output_args[]{*product, down};
            return operation(GraphOp::matmul, output_args);
        };
        auto result = append();
        if (!result) nodes_.erase(nodes_.begin() + before, nodes_.end());
        return result;
    });
}

Result<NodeId> Graph::scaled_dot_product_attention(NodeId query, NodeId key, NodeId value,
    std::optional<NodeId> additive_mask, bool causal, std::size_t causal_offset) {
    return detail::guard([&]() -> Result<NodeId> {
        for (const auto id : {query, key, value}) {
            if (id >= nodes_.size())
                return detail::fail(ErrorCode::graph, "Invalid attention node");
            const auto& n = nodes_[id];
            if (n.dtype != DType::f32)
                return detail::fail(ErrorCode::dtype, "Attention requires F32");
            if (n.shape.size() != 2 && n.shape.size() != 3)
                return detail::fail(ErrorCode::invalid_shape, "Attention input rank must be two or three");
        }
        const auto& q = nodes_[query].shape;
        const auto& k = nodes_[key].shape;
        const auto& v = nodes_[value].shape;
        const auto batch = [](const Shape& shape) { return shape.size() == 3 ? shape[0] : std::size_t(1); };
        const auto seq = [](const Shape& shape) { return shape[shape.size()-2]; };
        const auto b = batch(q), queries = seq(q), keys = seq(k);
        if (!q.back())
            return detail::fail(ErrorCode::invalid_shape, "Attention query/key feature width must be positive");
        if (batch(k) != b || batch(v) != b || k.back() != q.back() || seq(v) != keys)
            return detail::fail(ErrorCode::incompatible_shape, "Attention batch, query/key features, or key/value sequence lengths differ");
        if (causal && queries && causal_offset > std::numeric_limits<std::size_t>::max() - (queries-1))
            return detail::fail(ErrorCode::overflow, "Attention causal query position overflows");
        const Shape q4{b,1,queries,q.back()}, k4{b,1,keys,k.back()}, v4{b,1,keys,v.back()};
        const Shape output = q.size() == 3 ? Shape{b,queries,v.back()} : Shape{queries,v.back()};
        std::optional<Shape> mask4;
        if (additive_mask) {
            if (*additive_mask >= nodes_.size())
                return detail::fail(ErrorCode::graph, "Invalid attention mask node");
            const auto& mask = nodes_[*additive_mask];
            if (mask.dtype != DType::f32)
                return detail::fail(ErrorCode::dtype, "Attention mask requires F32");
            const Shape scores{b,queries,keys};
            auto shape = broadcast_shape(scores, mask.shape);
            if (!shape || *shape != scores)
                return detail::fail(ErrorCode::incompatible_shape, "Attention mask does not broadcast to [batch, query, key]");
            if (mask.shape.size() == 3)
                mask4 = Shape{mask.shape[0],1,mask.shape[1],mask.shape[2]};
        }
        const auto before = nodes_.size();
        auto reshape = [&](NodeId id, const Shape& shape) -> Result<NodeId> {
            GraphParameters p; p.reshape_shape = shape;
            const NodeId args[]{id};
            return operation(GraphOp::reshape, args, std::move(p));
        };
        auto append = [&]() -> Result<NodeId> {
            auto qn=reshape(query,q4); if (!qn) return std::unexpected(qn.error());
            auto kn=reshape(key,k4); if (!kn) return std::unexpected(kn.error());
            auto vn=reshape(value,v4); if (!vn) return std::unexpected(vn.error());
            std::vector<NodeId> args{*qn,*kn,*vn};
            if (additive_mask) {
                if (mask4) {
                    auto mn=reshape(*additive_mask,*mask4); if (!mn) return std::unexpected(mn.error());
                    args.push_back(*mn);
                } else args.push_back(*additive_mask);
            }
            GraphParameters p; p.causal=causal; p.causal_offset=causal_offset;
            auto result=operation(GraphOp::multihead_attention,args,std::move(p));
            if (!result) return std::unexpected(result.error());
            return reshape(*result,output);
        };
        // The append lambda may allocate its own vector/copies; guard it
        // separately so an allocation error also rolls back staged nodes.
        auto result=detail::guard(append);
        if (!result) nodes_.erase(nodes_.begin()+before,nodes_.end());
        return result;
    });
}

Result<NodeId> Graph::training_batch_cross_entropy(NodeId logits,const TrainingBatch& batch,
    CrossEntropyOptions options) {
    return detail::guard([&]() -> Result<NodeId> {
        if (logits>=nodes_.size()) return detail::fail(ErrorCode::graph,"Invalid training logits node");
        if (nodes_[logits].dtype!=DType::f32)
            return detail::fail(ErrorCode::dtype,"Sequence logits require F32");
        const auto& shape=nodes_[logits].shape;
        if (shape.size()!=3 || shape[0]!=batch.batch_size || shape[1]!=batch.time || !shape[2])
            return detail::fail(ErrorCode::incompatible_shape,"Logits and training batch differ");
        if (options.nonfinite_policy!=NonfiniteLogitsPolicy::error ||
            (options.empty_policy!=EmptyLossPolicy::error && options.empty_policy!=EmptyLossPolicy::zero))
            return detail::fail(ErrorCode::unsupported,"Unknown cross entropy policy");
        auto mask=training_batch_supervision_mask(batch);
        if (!mask) return std::unexpected(mask.error());
        for (std::size_t b=0;b<batch.batch_size;++b)
            for (std::size_t t=0;t<batch.lengths[b];++t) {
                const auto label=batch.labels[b*batch.time+t];
                if ((!options.ignored_id || label!=*options.ignored_id) && label>=shape[2])
                    return detail::fail(ErrorCode::index,"Sequence label is outside classes");
            }
        GraphParameters p;
        p.sequence_labels=batch.labels;
        p.ignored_class_id=options.ignored_id;
        p.class_empty_zero=options.empty_policy==EmptyLossPolicy::zero;
        const auto before=nodes_.size();
        auto append=[&]() -> Result<NodeId> {
            auto id=constant(std::move(*mask));if (!id) return std::unexpected(id.error());
            const NodeId args[]{logits,*id};
            return operation(GraphOp::masked_sequence_cross_entropy,args,std::move(p));
        };
        auto result=detail::guard(append);
        if (!result) nodes_.erase(nodes_.begin()+before,nodes_.end());
        return result;
    });
}

Result<NodeId> Graph::training_batch_embedding(NodeId table,const TrainingBatch& batch) {
    return detail::guard([&]() -> Result<NodeId> {
        if (table>=nodes_.size()) return detail::fail(ErrorCode::graph,"Invalid embedding table node");
        if (nodes_[table].dtype!=DType::f32)
            return detail::fail(ErrorCode::dtype,"Embedding table requires F32");
        if (nodes_[table].shape.size()!=2)
            return detail::fail(ErrorCode::invalid_shape,"Embedding table must have rank two");
        auto tokens=training_batch_token_indices(batch);
        if (!tokens) return std::unexpected(tokens.error());
        GraphParameters p;
        p.embedding_indices_shape={batch.batch_size,batch.time};
        p.selected_indices=std::move(*tokens);
        // Padding is positional, not a reserved embedding ID: the training
        // loss mask determines which positions contribute gradients.
        const NodeId input[]{table};
        return operation(GraphOp::embedding,input,std::move(p));
    });
}

Result<NodeId> Graph::training_batch_self_attention(NodeId query,NodeId key,NodeId value,
    const TrainingBatch& batch,AttentionMaskOptions options) {
    return detail::guard([&]() -> Result<NodeId> {
        for (const auto id:{query,key,value}) {
            if (id>=nodes_.size()) return detail::fail(ErrorCode::graph,"Invalid training attention node");
            const auto& n=nodes_[id];
            if (n.dtype!=DType::f32) return detail::fail(ErrorCode::dtype,"Training attention requires F32");
            if (n.shape.size()!=4 || n.shape[0]!=batch.batch_size || n.shape[2]!=batch.time)
                return detail::fail(ErrorCode::incompatible_shape,"Training attention requires [batch,heads,time,depth]");
        }
        const auto& q=nodes_[query].shape;
        const auto& k=nodes_[key].shape;
        const auto& v=nodes_[value].shape;
        if (!q[1] || !k[1] || !q[3] || q[1]%k[1] || k[1]!=v[1] || k[3]!=q[3])
            return detail::fail(ErrorCode::incompatible_shape,"Incompatible training attention heads or depth");
        auto mask=training_batch_attention_mask(batch,options);if (!mask) return std::unexpected(mask.error());
        const auto before=nodes_.size();
        auto append=[&]() -> Result<NodeId> {
            auto mask_id=constant(std::move(*mask));if (!mask_id) return std::unexpected(mask_id.error());
            const NodeId args[]{query,key,value,*mask_id};
            // Causality/window/padding are already encoded in the additive mask.
            return operation(GraphOp::multihead_attention,args);
        };
        auto result=detail::guard(append);
        if (!result) nodes_.erase(nodes_.begin()+before,nodes_.end());
        return result;
    });
}

Result<NodeId> Graph::multihead_rope(NodeId input,std::size_t rotary_dimension,
    std::size_t position_offset,double theta) {
    return detail::guard([&]() -> Result<NodeId> {
        if (input>=nodes_.size()) return detail::fail(ErrorCode::graph,"Invalid multihead RoPE input");
        const auto& node=nodes_[input];
        if (node.dtype!=DType::f32) return detail::fail(ErrorCode::dtype,"Multihead RoPE requires F32");
        if (node.shape.size()!=4)
            return detail::fail(ErrorCode::invalid_shape,"Multihead RoPE requires [batch,heads,time,features]");
        const Shape original=node.shape;
        auto planes=elements(Shape{original[0],original[1]});
        if (!planes) return std::unexpected(planes.error());
        const Shape flat{*planes,original[2],original[3]};
        if (auto valid=validate_rope_shape(flat,rotary_dimension,position_offset,theta); !valid)
            return std::unexpected(valid.error());
        GraphParameters reshape_in;reshape_in.reshape_shape=flat;
        GraphParameters rotate;rotate.rotary_dimension=rotary_dimension;
        rotate.rotary_position_offset=position_offset;rotate.rotary_theta=theta;
        GraphParameters reshape_out;reshape_out.reshape_shape=original;
        const auto before=nodes_.size();
        auto append=[&]() -> Result<NodeId> {
            const NodeId in[]{input};
            auto flattened=operation(GraphOp::reshape,in,std::move(reshape_in));
            if (!flattened) return std::unexpected(flattened.error());
            const NodeId r[]{*flattened};
            auto rotated=operation(GraphOp::rope,r,std::move(rotate));
            if (!rotated) return std::unexpected(rotated.error());
            const NodeId out[]{*rotated};
            return operation(GraphOp::reshape,out,std::move(reshape_out));
        };
        auto result=detail::guard(append);
        if (!result) nodes_.erase(nodes_.begin()+before,nodes_.end());
        return result;
    });
}

Result<NodeId> Graph::split_attention_heads(NodeId projected,std::size_t heads) {
    return detail::guard([&]() -> Result<NodeId> {
        if (projected>=nodes_.size()) return detail::fail(ErrorCode::graph,"Invalid projected attention node");
        const auto& node=nodes_[projected];
        if (node.dtype!=DType::f32) return detail::fail(ErrorCode::dtype,"Attention projection requires F32");
        const auto& shape=node.shape;
        if (shape.size()!=3 || !heads || !shape[2] || shape[2]%heads)
            return detail::fail(ErrorCode::invalid_shape,"Attention projection requires [batch,time,heads*depth] and positive divisible heads");
        GraphParameters flat;flat.reshape_shape={shape[0],shape[1],heads,shape[2]/heads};
        GraphParameters transpose;transpose.permutation={0,2,1,3};
        const auto before=nodes_.size();
        auto append=[&]() -> Result<NodeId> {
            const NodeId in[]{projected};auto split=operation(GraphOp::reshape,in,std::move(flat));
            if (!split) return std::unexpected(split.error());
            const NodeId args[]{*split};return operation(GraphOp::transpose,args,std::move(transpose));
        };
        auto result=detail::guard(append);
        if (!result) nodes_.erase(nodes_.begin()+before,nodes_.end());
        return result;
    });
}
Result<NodeId> Graph::merge_attention_heads(NodeId heads_output) {
    return detail::guard([&]() -> Result<NodeId> {
        if (heads_output>=nodes_.size()) return detail::fail(ErrorCode::graph,"Invalid attention heads node");
        const auto& node=nodes_[heads_output];
        if (node.dtype!=DType::f32) return detail::fail(ErrorCode::dtype,"Attention heads require F32");
        const auto& shape=node.shape;
        if (shape.size()!=4 || !shape[1] || !shape[3])
            return detail::fail(ErrorCode::invalid_shape,"Attention heads require [batch,heads,time,depth] with positive heads and depth");
        auto hidden=elements(Shape{shape[1],shape[3]});
        if (!hidden) return std::unexpected(hidden.error());
        GraphParameters flat;flat.reshape_shape={shape[0],shape[2],*hidden};
        GraphParameters transpose;transpose.permutation={0,2,1,3};
        const auto before=nodes_.size();
        auto append=[&]() -> Result<NodeId> {
            const NodeId in[]{heads_output};auto reordered=operation(GraphOp::transpose,in,std::move(transpose));
            if (!reordered) return std::unexpected(reordered.error());
            const NodeId args[]{*reordered};return operation(GraphOp::reshape,args,std::move(flat));
        };
        auto result=detail::guard(append);
        if (!result) nodes_.erase(nodes_.begin()+before,nodes_.end());
        return result;
    });
}

Result<NodeId> Graph::transformer_block(NodeId input,GraphTransformerAttentionWeights w,
    GraphTransformerBlockOptions options) {
    return detail::guard([&]() -> Result<NodeId> {
        for (const auto id:{input,w.query,w.key,w.value,w.output}) {
            if (id>=nodes_.size()) return detail::fail(ErrorCode::graph,"Invalid Transformer node");
            if (nodes_[id].dtype!=DType::f32) return detail::fail(ErrorCode::dtype,"Transformer requires F32");
        }
        const auto& x=nodes_[input].shape;
        if (x.size()!=3 || !x[0] || !x[1] || !x[2])
            return detail::fail(ErrorCode::invalid_shape,"Expected positive [batch, tokens, hidden]");
        const auto b=x[0],t=x[1],h=x[2];
        const auto qh=options.query_heads,kh=options.kv_heads,d=options.depth;
        if (!qh || !kh || !d || qh%kh)
            return detail::fail(ErrorCode::invalid_shape,"Invalid grouped attention heads or depth");
        if (!(options.epsilon>0) || !std::isfinite(options.epsilon))
            return detail::fail(ErrorCode::invalid_data,"RMS epsilon must be finite and positive");
        auto qw=elements(Shape{qh,d}),kw=elements(Shape{kh,d});
        if (!qw) return std::unexpected(qw.error());
        if (!kw) return std::unexpected(kw.error());
        if (nodes_[w.query].shape!=Shape{h,*qw} || nodes_[w.key].shape!=Shape{h,*kw} ||
            nodes_[w.value].shape!=Shape{h,*kw} || nodes_[w.output].shape!=Shape{*qw,h})
            return detail::fail(ErrorCode::incompatible_shape,"Transformer weight shape mismatch");
        if (options.additive_mask) {
            const auto id=*options.additive_mask;
            if (id>=nodes_.size()) return detail::fail(ErrorCode::graph,"Invalid Transformer mask node");
            if (nodes_[id].dtype!=DType::f32) return detail::fail(ErrorCode::dtype,"Transformer mask requires F32");
            const Shape scores{b,qh,t,t};
            auto mask=broadcast_shape(scores,nodes_[id].shape);
            if (!mask || *mask!=scores) return detail::fail(ErrorCode::incompatible_shape,"Invalid attention mask shape");
        }
        if (options.attention_scale) {
            const auto id=*options.attention_scale;
            if (id>=nodes_.size()) return detail::fail(ErrorCode::graph,"Invalid Transformer attention scale node");
            if (nodes_[id].dtype!=DType::f32) return detail::fail(ErrorCode::dtype,"Transformer attention scale requires F32");
            if (nodes_[id].shape!=Shape{h}) return detail::fail(ErrorCode::incompatible_shape,"Transformer attention scale must have shape [hidden]");
        }
        if (options.rotary) {
            const auto& rotary=*options.rotary;
            if (auto valid=validate_rope_shape(Shape{t,d},rotary.dimension,rotary.position_offset,rotary.theta); !valid)
                return std::unexpected(valid.error());
        }
        GraphOp activation=GraphOp::gelu;
        if (options.feed_forward) {
            const auto& f=*options.feed_forward;
            for (const auto id:{f.up,f.down}) {
                if (id>=nodes_.size()) return detail::fail(ErrorCode::graph,"Invalid Transformer feed-forward node");
                if (nodes_[id].dtype!=DType::f32) return detail::fail(ErrorCode::dtype,"Transformer feed-forward requires F32");
            }
            const auto& up=nodes_[f.up].shape;
            if (up.size()!=2 || up[0]!=h || !up[1] || nodes_[f.down].shape!=Shape{up[1],h})
                return detail::fail(ErrorCode::incompatible_shape,"Transformer feed-forward weight shape mismatch");
            switch (f.activation) {
                case ActivationOp::sigmoid: activation=GraphOp::sigmoid; break;
                case ActivationOp::silu: activation=GraphOp::silu; break;
                case ActivationOp::gelu: activation=GraphOp::gelu; break;
                case ActivationOp::tanh: activation=GraphOp::tanh; break;
                default: return detail::fail(ErrorCode::unsupported,"Unsupported feed-forward activation");
            }
        }
        const auto before=nodes_.size();
        auto unary=[&](GraphOp op,NodeId arg,GraphParameters p={}) {
            const NodeId args[]{arg};return operation(op,args,std::move(p));
        };
        auto binary=[&](GraphOp op,NodeId lhs,NodeId rhs) {
            const NodeId args[]{lhs,rhs};return operation(op,args);
        };
        auto append=[&]() -> Result<NodeId> {
            GraphParameters norm;norm.epsilon=options.epsilon;
            Result<NodeId> normalized=detail::fail(ErrorCode::graph,"Missing Transformer normalization");
            if (options.attention_scale) {
                const NodeId args[]{input,*options.attention_scale};
                normalized=operation(GraphOp::rms_norm_affine,args,norm);
            } else normalized=unary(GraphOp::rms_norm,input,norm);
            if (!normalized) return std::unexpected(normalized.error());
            auto pq=binary(GraphOp::matmul,*normalized,w.query);if (!pq) return std::unexpected(pq.error());
            auto pk=binary(GraphOp::matmul,*normalized,w.key);if (!pk) return std::unexpected(pk.error());
            auto pv=binary(GraphOp::matmul,*normalized,w.value);if (!pv) return std::unexpected(pv.error());
            auto q=split_attention_heads(*pq,qh);if (!q) return std::unexpected(q.error());
            auto k=split_attention_heads(*pk,kh);if (!k) return std::unexpected(k.error());
            auto v=split_attention_heads(*pv,kh);if (!v) return std::unexpected(v.error());
            if (options.rotary) {
                const auto& rotary=*options.rotary;
                q=multihead_rope(*q,rotary.dimension,rotary.position_offset,rotary.theta);
                if (!q) return std::unexpected(q.error());
                k=multihead_rope(*k,rotary.dimension,rotary.position_offset,rotary.theta);
                if (!k) return std::unexpected(k.error());
            }
            std::vector<NodeId> args{*q,*k,*v};if (options.additive_mask) args.push_back(*options.additive_mask);
            GraphParameters att;att.causal=options.causal;
            auto context=operation(GraphOp::multihead_attention,args,att);if (!context) return std::unexpected(context.error());
            auto merged=merge_attention_heads(*context);if (!merged) return std::unexpected(merged.error());
            auto projected=binary(GraphOp::matmul,*merged,w.output);if (!projected) return std::unexpected(projected.error());
            auto residual=binary(GraphOp::add,input,*projected);if (!residual) return std::unexpected(residual.error());
            if (!options.feed_forward) return residual;
            auto ff_norm=unary(GraphOp::rms_norm,*residual,norm);if (!ff_norm) return std::unexpected(ff_norm.error());
            auto up=binary(GraphOp::matmul,*ff_norm,options.feed_forward->up);if (!up) return std::unexpected(up.error());
            auto act=unary(activation,*up);if (!act) return std::unexpected(act.error());
            auto down=binary(GraphOp::matmul,*act,options.feed_forward->down);if (!down) return std::unexpected(down.error());
            return binary(GraphOp::add,*residual,*down);
        };
        auto result=detail::guard(append);
        if (!result) nodes_.erase(nodes_.begin()+before,nodes_.end());
        return result;
    });
}

Result<NodeId> Graph::gated_transformer_block(NodeId input,GraphGatedTransformerWeights w,
    GraphGatedTransformerOptions options) {
    return detail::guard([&]() -> Result<NodeId> {
        for (const auto id:{input,w.attention_norm,w.feed_forward_norm,w.gate,w.up,w.down}) {
            if (id>=nodes_.size()) return detail::fail(ErrorCode::graph,"Invalid gated Transformer node");
            if (nodes_[id].dtype!=DType::f32) return detail::fail(ErrorCode::dtype,"Gated Transformer requires F32");
        }
        if (options.activation!=GatedFeedForwardOp::swiglu && options.activation!=GatedFeedForwardOp::geglu)
            return detail::fail(ErrorCode::unsupported,"Unsupported gated activation");
        const auto& shape=nodes_[input].shape;
        if (shape.size()!=3 || !shape[0] || !shape[1] || !shape[2])
            return detail::fail(ErrorCode::invalid_shape,"Expected positive [batch, tokens, hidden]");
        const auto h=shape[2];
        if (nodes_[w.attention_norm].shape!=Shape{h} || nodes_[w.feed_forward_norm].shape!=Shape{h})
            return detail::fail(ErrorCode::incompatible_shape,"Gated Transformer normalization scale shape differs");
        const auto& gate=nodes_[w.gate].shape;
        if (gate.size()!=2 || gate[0]!=h || !gate[1] || nodes_[w.up].shape!=gate ||
            nodes_[w.down].shape!=Shape{gate[1],h})
            return detail::fail(ErrorCode::incompatible_shape,"Gated Transformer feed-forward weight shape differs");
        GraphTransformerBlockOptions attention;
        attention.query_heads=options.query_heads;attention.kv_heads=options.kv_heads;
        attention.depth=options.depth;attention.epsilon=options.epsilon;attention.causal=options.causal;
        attention.additive_mask=options.additive_mask;attention.attention_scale=w.attention_norm;
        attention.rotary=options.rotary;
        const auto before=nodes_.size();
        auto append=[&]() -> Result<NodeId> {
            auto residual=transformer_block(input,w.attention,attention);if (!residual) return std::unexpected(residual.error());
            GraphParameters norm;norm.epsilon=options.epsilon;
            const NodeId scale_args[]{*residual,w.feed_forward_norm};
            auto normalized=operation(GraphOp::rms_norm_affine,scale_args,norm);
            if (!normalized) return std::unexpected(normalized.error());
            auto gated=gated_feed_forward(*normalized,w.gate,w.up,w.down,options.activation);
            if (!gated) return std::unexpected(gated.error());
            const NodeId out[]{*residual,*gated};
            return operation(GraphOp::add,out);
        };
        auto result=detail::guard(append);
        if (!result) nodes_.erase(nodes_.begin()+before,nodes_.end());
        return result;
    });
}

Result<NodeId> Graph::training_batch_transformer_block(NodeId input,GraphTransformerAttentionWeights weights,
    const TrainingBatch& batch,GraphTransformerBlockOptions options,std::optional<std::size_t> window,
    std::size_t max_mask_bytes) {
    return detail::guard([&]() -> Result<NodeId> {
        if (input>=nodes_.size()) return detail::fail(ErrorCode::graph,"Invalid training Transformer input");
        const auto& x=nodes_[input];
        if (x.dtype!=DType::f32) return detail::fail(ErrorCode::dtype,"Training Transformer requires F32");
        if (x.shape.size()!=3 || x.shape[0]!=batch.batch_size || x.shape[1]!=batch.time)
            return detail::fail(ErrorCode::incompatible_shape,"Training Transformer input and batch differ");
        if (options.additive_mask) return detail::fail(ErrorCode::invalid_data,"Training Transformer owns its padding mask");
        AttentionMaskOptions masking;masking.causal=options.causal;masking.window=window;masking.max_bytes=max_mask_bytes;
        auto mask=training_batch_attention_mask(batch,masking);if (!mask) return std::unexpected(mask.error());
        const auto before=nodes_.size();
        auto append=[&]() -> Result<NodeId> {
            auto id=constant(std::move(*mask));if (!id) return std::unexpected(id.error());
            options.additive_mask=*id;options.causal=false;
            return transformer_block(input,weights,std::move(options));
        };
        auto result=detail::guard(append);
        if (!result) nodes_.erase(nodes_.begin()+before,nodes_.end());
        return result;
    });
}
Result<NodeId> Graph::training_batch_gated_transformer_block(NodeId input,GraphGatedTransformerWeights weights,
    const TrainingBatch& batch,GraphGatedTransformerOptions options,std::optional<std::size_t> window,
    std::size_t max_mask_bytes) {
    return detail::guard([&]() -> Result<NodeId> {
        if (input>=nodes_.size()) return detail::fail(ErrorCode::graph,"Invalid training Transformer input");
        const auto& x=nodes_[input];
        if (x.dtype!=DType::f32) return detail::fail(ErrorCode::dtype,"Training Transformer requires F32");
        if (x.shape.size()!=3 || x.shape[0]!=batch.batch_size || x.shape[1]!=batch.time)
            return detail::fail(ErrorCode::incompatible_shape,"Training Transformer input and batch differ");
        if (options.additive_mask) return detail::fail(ErrorCode::invalid_data,"Training Transformer owns its padding mask");
        AttentionMaskOptions masking;masking.causal=options.causal;masking.window=window;masking.max_bytes=max_mask_bytes;
        auto mask=training_batch_attention_mask(batch,masking);if (!mask) return std::unexpected(mask.error());
        const auto before=nodes_.size();
        auto append=[&]() -> Result<NodeId> {
            auto id=constant(std::move(*mask));if (!id) return std::unexpected(id.error());
            options.additive_mask=*id;options.causal=false;
            return gated_transformer_block(input,weights,std::move(options));
        };
        auto result=detail::guard(append);
        if (!result) nodes_.erase(nodes_.begin()+before,nodes_.end());
        return result;
    });
}

} // namespace cx::tensor
