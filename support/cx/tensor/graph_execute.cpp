#include "pixel_shuffle.hpp"
#include "adaptive_pool.hpp"
#include "rope.hpp"
#include "recurrent.hpp"
#include "scatter_reduce.hpp"
// SPDX-License-Identifier: Apache-2.0
#include "graph.hpp"
#include "ops.hpp"
#include "join.hpp"
#include "repeat.hpp"
#include "index_ops.hpp"
#include "where.hpp"
#include "compare.hpp"
#include "l2_norm_backward.hpp"
#include "distance.hpp"
#include "sort.hpp"
#include "loss.hpp"
#include "loss_more.hpp"
#include "masked_mse_loss.hpp"
#include "masked_huber_loss.hpp"
#include "label_smoothed_cross_entropy.hpp"
#include "tensor_masked_sequence_loss.hpp"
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
            if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Graph execution cancelled");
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
            if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Graph execution cancelled");
            if (id >= nodes_.size()) return detail::fail(ErrorCode::graph, "Graph output ID is outside the graph");
            pending.push_back(id);
        }
        while (!pending.empty()) {
            if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Graph execution cancelled");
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
            if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Graph execution cancelled");
            if (!needed[id]) continue;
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
            case GraphOp::maximum: value = binary(BinaryOp::maximum, input(0), input(1)); break;
            case GraphOp::minimum: value = binary(BinaryOp::minimum, input(0), input(1)); break;
            case GraphOp::matmul: value = matmul(input(0), input(1)); break;
            case GraphOp::relu: value = unary(UnaryOp::relu, input(0)); break;
            case GraphOp::cross_entropy: {
                CrossEntropyOptions options;
                options.ignored_id = node.parameters.ignored_class_id;
                if (node.parameters.class_empty_zero) options.empty_policy = EmptyLossPolicy::zero;
                auto loss = cross_entropy(input(0), node.parameters.cross_entropy_labels, options);
                if (!loss) return std::unexpected(loss.error());
                value = full({}, loss->value);
                break;
            }
            case GraphOp::negative_log_likelihood: {
                NegativeLogLikelihoodOptions options;
                options.ignored_id = node.parameters.ignored_class_id;
                if (node.parameters.class_empty_zero)
                    options.empty_policy = EmptyNegativeLogLikelihoodPolicy::zero;
                auto loss = negative_log_likelihood(input(0), node.parameters.nll_labels, options);
                if (!loss) return std::unexpected(loss.error());
                value = full({}, loss->value);
                break;
            }
            case GraphOp::masked_sequence_cross_entropy: {
                const auto logits = input(0);
                CrossEntropyOptions options;
                options.ignored_id = node.parameters.ignored_class_id;
                if (node.parameters.class_empty_zero) options.empty_policy = EmptyLossPolicy::zero;
                auto loss = masked_sequence_cross_entropy_with_mask(logits, node.parameters.sequence_labels, input(1), options);
                if (!loss) return std::unexpected(loss.error());
                value = full({}, loss->value);
                break;
            }
            case GraphOp::lstm_hidden:
            case GraphOp::lstm_cell_state: {
                LstmWeights weights{input(3),input(4),{},{}};
                if(node.inputs.size()==7) {
                    weights.input_bias=input(5);weights.recurrent_bias=input(6);
                } else if(node.inputs.size()==6) {
                    if(node.parameters.lstm_recurrent_bias_only) weights.recurrent_bias=input(5);
                    else weights.input_bias=input(5);
                }
                auto state=lstm_cell(input(0),input(1),input(2),weights);
                if(!state)return std::unexpected(state.error());
                value=node.op==GraphOp::lstm_hidden ? std::move(state->hidden) : std::move(state->cell);
                break;
            }
            case GraphOp::gru_cell: {
                GruWeights weights{input(2), input(3), {}, {}};
                if (node.inputs.size() == 6) {
                    weights.input_bias = input(4);
                    weights.recurrent_bias = input(5);
                } else if (node.inputs.size() == 5) {
                    if (node.parameters.gru_recurrent_bias_only) weights.recurrent_bias = input(4);
                    else weights.input_bias = input(4);
                }
                value = gru_cell(input(0), input(1), weights);
                break;
            }
            case GraphOp::clamp:
                value = clamp(input(0), *node.parameters.clamp_min, *node.parameters.clamp_max);
                break;
            case GraphOp::abs: value = unary(UnaryOp::abs, input(0)); break;
            case GraphOp::neg: value = unary(UnaryOp::neg, input(0)); break;
            case GraphOp::expm1: value = unary(UnaryOp::expm1, input(0)); break;
            case GraphOp::exp: value = unary(UnaryOp::exp, input(0)); break;
            case GraphOp::sqrt: value = unary(UnaryOp::sqrt, input(0)); break;
            case GraphOp::log1p: value = unary(UnaryOp::log1p, input(0)); break;
            case GraphOp::log: value = unary(UnaryOp::log, input(0)); break;
            case GraphOp::sum: value = reduce(input(0), ReduceOp::sum, node.parameters.axis, node.parameters.keep_dims); break;
            case GraphOp::mean: value = reduce(input(0), ReduceOp::mean, node.parameters.axis, node.parameters.keep_dims); break;
            case GraphOp::reduce_max: value = reduce(input(0), ReduceOp::maximum, node.parameters.axis, node.parameters.keep_dims); break;
            case GraphOp::reduce_min: value = reduce(input(0), ReduceOp::minimum, node.parameters.axis, node.parameters.keep_dims); break;
            case GraphOp::eq: value = compare(CompareOp::eq, input(0), input(1)); break;
            case GraphOp::ne: value = compare(CompareOp::ne, input(0), input(1)); break;
            case GraphOp::lt: value = compare(CompareOp::lt, input(0), input(1)); break;
            case GraphOp::le: value = compare(CompareOp::le, input(0), input(1)); break;
            case GraphOp::gt: value = compare(CompareOp::gt, input(0), input(1)); break;
            case GraphOp::ge: value = compare(CompareOp::ge, input(0), input(1)); break;
            case GraphOp::isfinite: value = isfinite(input(0)); break;
            case GraphOp::isnan: value = isnan(input(0)); break;
            case GraphOp::label_smoothed_cross_entropy: {
                LabelSmoothedCrossEntropyOptions options;
                options.class_axis = *node.parameters.axis;
                options.smoothing = node.parameters.label_smoothing;
                options.cross_entropy.ignored_id = node.parameters.ignored_class_id;
                if (node.parameters.class_empty_zero) options.cross_entropy.empty_policy = EmptyLossPolicy::zero;
                options.stop = stop;
                auto loss = label_smoothed_cross_entropy(input(0), node.parameters.class_targets, options);
                if (!loss) return std::unexpected(loss.error());
                value = full({}, loss->value);
                break;
            }
            case GraphOp::masked_huber_loss:
            case GraphOp::masked_mean_squared_error: {
                MeanLossOptions options;
                if (node.parameters.masked_empty_zero) options.empty_policy=EmptyLossPolicy::zero;
                auto loss=node.op == GraphOp::masked_mean_squared_error
                    ? masked_mean_squared_error(input(0),input(1),input(2),options)
                    : masked_huber_loss(input(0),input(1),input(2),node.parameters.huber_delta,options);
                if (!loss) return std::unexpected(loss.error());
                value=full({},loss->value);
                break;
            }
            case GraphOp::mean_absolute_error:
            case GraphOp::mean_bce_with_logits:
            case GraphOp::mean_huber_loss:
            case GraphOp::mean_squared_error: {
                auto loss = node.op == GraphOp::mean_squared_error
                    ? mean_squared_error(input(0), input(1))
                    : node.op == GraphOp::mean_huber_loss
                        ? mean_huber_loss(input(0), input(1), node.parameters.huber_delta)
                        : node.op == GraphOp::mean_bce_with_logits
                            ? mean_bce_with_logits(input(0), input(1))
                            : mean_absolute_error(input(0), input(1));
                if (!loss) return std::unexpected(loss.error());
                value = full({},loss->value);
                break;
            }
            case GraphOp::top_k_values:
            case GraphOp::sort_values: {
                auto sorted = node.op == GraphOp::sort_values
                    ? sort(input(0), *node.parameters.axis,
                        node.parameters.sort_descending ? SortOrder::descending : SortOrder::ascending)
                    : top_k(input(0), *node.parameters.axis, *node.parameters.top_k_count,
                        node.parameters.top_k_smallest ? TopKMode::smallest : TopKMode::largest);
                if (!sorted) return std::unexpected(sorted.error());
                value = std::move(sorted->values);
                break;
            }
            case GraphOp::l1_distance:
                value = l1_distance(input(0), input(1), static_cast<std::ptrdiff_t>(*node.parameters.axis),
                    node.parameters.keep_dims);
                break;
            case GraphOp::l2_distance:
                value = l2_distance(input(0), input(1), static_cast<std::ptrdiff_t>(*node.parameters.axis),
                    node.parameters.keep_dims);
                break;
            case GraphOp::dot:
                value = dot(input(0), input(1), static_cast<std::ptrdiff_t>(*node.parameters.axis),
                    node.parameters.keep_dims);
                break;
            case GraphOp::cosine_similarity:
                value = cosine_similarity(input(0), input(1), static_cast<std::ptrdiff_t>(*node.parameters.axis),
                    node.parameters.keep_dims);
                break;
            case GraphOp::l2_norm:
                value = l2_norm(input(0), static_cast<std::ptrdiff_t>(*node.parameters.axis), node.parameters.keep_dims, stop);
                break;
            case GraphOp::where:
                value = where(input(0), input(1), input(2), default_max_bytes);
                break;
            case GraphOp::slice_assign:
                value = slice_assign(input(0), *node.parameters.axis, node.parameters.slice_first,
                    node.parameters.slice_last, node.parameters.slice_step, input(1));
                break;
            case GraphOp::scatter_sum:
            case GraphOp::scatter_mean:
                value = scatter_reduce(input(0), *node.parameters.axis,
                    Indices{{node.parameters.selected_indices.size()}, node.parameters.selected_indices},
                    input(1), node.op == GraphOp::scatter_mean ? ScatterReduceOp::mean : ScatterReduceOp::sum,
                    node.parameters.scatter_include_base);
                break;
            case GraphOp::scatter_add:
                value = scatter_add(input(0), *node.parameters.axis,
                                    node.parameters.selected_indices, input(1));
                break;
            case GraphOp::embedding: {
                std::vector<std::size_t> ids;
                ids.reserve(node.parameters.selected_indices.size());
                for (auto index : node.parameters.selected_indices)
                    ids.push_back(static_cast<std::size_t>(index));
                auto flat = embedding(input(0), ids);
                if (!flat) return std::unexpected(flat.error());
                auto view = flat->view();
                auto layout = reshape(view.layout, node.shape);
                if (!layout) return std::unexpected(layout.error());
                value = pack(TensorView{std::move(*layout), view.storage});
                break;
            }
            case GraphOp::gather:
                value = gather(input(0), *node.parameters.axis,
                    Indices{node.parameters.gather_indices_shape, node.parameters.selected_indices});
                break;
            case GraphOp::index_select:
                value = index_select(input(0), *node.parameters.axis, node.parameters.selected_indices);
                break;
            case GraphOp::broadcast_to: {
                const auto source = input(0);
                Layout layout{source.dtype(), node.shape, std::vector<std::size_t>(node.shape.size(), 0),
                              source.layout.offset};
                const auto lead = node.shape.size() - source.shape().size();
                for (std::size_t d = 0; d < source.shape().size(); ++d)
                    if (source.shape()[d] != 1)
                        layout.strides[lead + d] = source.layout.strides[d];
                value = pack(TensorView{std::move(layout), source.storage});
                break;
            }
            case GraphOp::repeat_interleave:
                value = repeat_interleave(input(0), *node.parameters.axis, node.parameters.repeat_counts);
                break;
            case GraphOp::tile:
                value = tile(input(0), node.parameters.tile_repetitions);
                break;
            case GraphOp::pad:
                value = pad(input(0), node.parameters.padding_before,
                            node.parameters.padding_after, node.parameters.padding_value);
                break;
            case GraphOp::stack:
            case GraphOp::concatenate: {
                std::vector<TensorView> parts;
                parts.reserve(node.inputs.size());
                for (auto id : node.inputs) parts.push_back(values[id]->view());
                value = node.op == GraphOp::stack
                    ? stack(parts, *node.parameters.axis)
                    : concatenate(parts, *node.parameters.axis);
                break;
            }
            case GraphOp::max_pool2d: value = max_pool2d(input(0), node.parameters.pooling); break;
            case GraphOp::average_pool2d: value = average_pool2d(input(0), node.parameters.pooling); break;
            case GraphOp::slice: {
                auto count = elements(node.shape);
                if (!count) return std::unexpected(count.error());
                // An empty logical slice has no reachable source bytes. Avoid
                // computing a view displacement beyond empty backing storage.
                if (!*count) {
                    value = Tensor::allocate(DType::f32, node.shape);
                    break;
                }
                auto source = input(0);
                auto layout = slice(source.layout, *node.parameters.axis,
                                    node.parameters.slice_first, node.parameters.slice_last,
                                    node.parameters.slice_step);
                if (!layout) return std::unexpected(layout.error());
                value = pack(TensorView{std::move(*layout), source.storage});
                break;
            }
            case GraphOp::max_adaptive_pool2d:
                value = max_adaptive_pool2d(input(0), node.parameters.adaptive_output_height,
                    node.parameters.adaptive_output_width);
                break;
            case GraphOp::average_adaptive_pool2d:
                value = average_adaptive_pool2d(input(0), node.parameters.adaptive_output_height,
                    node.parameters.adaptive_output_width);
                break;
            case GraphOp::rope:
                value = rope(input(0), node.parameters.rotary_dimension,
                    node.parameters.rotary_position_offset, node.parameters.rotary_theta);
                break;
            case GraphOp::pixel_shuffle:
                value = pixel_shuffle(input(0), node.parameters.pixel_scale, default_max_bytes, stop);
                break;
            case GraphOp::pixel_unshuffle:
                value = pixel_unshuffle(input(0), node.parameters.pixel_scale, default_max_bytes, stop);
                break;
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
            case GraphOp::layer_norm_affine:
                value = layer_norm_affine(input(0), input(1), input(2), *node.parameters.axis, node.parameters.epsilon);
                break;
            case GraphOp::rms_norm_affine:
                value = rms_norm_affine(input(0), input(1), *node.parameters.axis, node.parameters.epsilon);
                break;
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
            if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Graph execution cancelled");
            if (value->dtype() != node.dtype || value->shape() != node.shape)
                return detail::fail(ErrorCode::graph, "Graph output differs from declared metadata");
            values[id].emplace(std::move(*value));
        }
        std::vector<Tensor> result;
        result.reserve(outputs.size());
        for (auto id : outputs) {
            if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Graph execution cancelled");
            auto copy = values[id]->clone();
            if (!copy) return std::unexpected(copy.error());
            result.push_back(std::move(*copy));
        }
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Graph execution cancelled");
        return result;
    });
}

} // namespace cx::tensor
