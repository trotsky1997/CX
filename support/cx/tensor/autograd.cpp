// SPDX-License-Identifier: Apache-2.0
#include "autograd.hpp"
#include "multihead_attention_backward.hpp"
#include "activation_backward.hpp"
#include "log_softmax_backward.hpp"
#include "convolution_backward.hpp"
#include "convolution_transpose_backward.hpp"
#include "group_norm_backward.hpp"
#include "batch_norm_backward.hpp"
#include "resize2d_backward.hpp"
#include "tensordot_backward.hpp"
#include "dropout.hpp"
#include "pool_backward.hpp"
#include "ops.hpp"
#include "matmul.hpp"
#include "cpu_detail.hpp"
#include <cmath>
#include <limits>
#include <numbers>

namespace cx::tensor {
namespace {
Result<Tensor> unbroadcast(TensorView expanded, const Shape& target) {
    auto shape = broadcast_shape(expanded.layout.shape, target);
    if (!shape) return std::unexpected(shape.error());
    if (*shape != expanded.layout.shape)
        return detail::fail(ErrorCode::incompatible_shape, "Gradient cannot reduce to input shape");
    auto output = Tensor::allocate(DType::f32, target);
    if (!output) return std::unexpected(output.error());
    auto destination = output->view();
    auto count = elements(expanded.layout.shape);
    if (!count) return std::unexpected(count.error());
    for (std::size_t i = 0; i < *count; ++i) {
        auto index = index_from_linear(expanded.layout.shape, i);
        auto target_index = broadcast_index(index, target);
        auto value = read_f32(expanded, index);
        if (!value) return std::unexpected(value.error());
        auto previous = read_f32(destination, target_index);
        if (!previous) return std::unexpected(previous.error());
        auto written = write_f32(destination, target_index, *previous + *value);
        if (!written) return std::unexpected(written.error());
    }
    return std::move(*output);
}

Result<TensorView> transposed_last(TensorView value) {
    if (value.layout.shape.size() < 2)
        return detail::fail(ErrorCode::invalid_shape, "Matmul gradient requires rank at least two");
    Shape permutation(value.layout.shape.size());
    for (std::size_t i = 0; i < permutation.size(); ++i) permutation[i] = i;
    std::swap(permutation[permutation.size()-1], permutation[permutation.size()-2]);
    auto layout = transpose(value.layout, permutation);
    if (!layout) return std::unexpected(layout.error());
    return TensorView{std::move(*layout), value.storage};
}

Result<Tensor> reduction_backward(TensorView gradient, const Shape& input_shape,
                                 const GraphParameters& parameters, bool average, std::stop_token stop) {
    auto result = Tensor::allocate(DType::f32, input_shape);
    if (!result) return std::unexpected(result.error());
    auto count = elements(input_shape);
    if (!count) return std::unexpected(count.error());
    const auto width = parameters.axis ? input_shape[*parameters.axis] : *count;
    auto destination = result->view();
    for (std::size_t i = 0; i < *count; ++i) {
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
        auto index = index_from_linear(input_shape, i);
        Shape output_index;
        if (parameters.axis) {
            output_index = index;
            if (parameters.keep_dims) output_index[*parameters.axis] = 0;
            else output_index.erase(output_index.begin() + *parameters.axis);
        } else if (parameters.keep_dims) output_index.assign(input_shape.size(), 0);
        auto upstream = read_f32(gradient, output_index);
        if (!upstream) return std::unexpected(upstream.error());
        const auto value = average ? static_cast<float>(static_cast<double>(*upstream) / static_cast<double>(width)) : *upstream;
        auto status = write_f32(destination, index, value);
        if (!status) return std::unexpected(status.error());
    }
    return std::move(*result);
}

Result<Tensor> activation_backward(GraphOp op, TensorView x, TensorView g, std::stop_token stop) {
    ActivationOp operation{};
    switch(op) {
    case GraphOp::relu: operation=ActivationOp::relu; break;
    case GraphOp::sigmoid: operation=ActivationOp::sigmoid; break;
    case GraphOp::silu: operation=ActivationOp::silu; break;
    case GraphOp::gelu: operation=ActivationOp::gelu; break;
    case GraphOp::tanh: operation=ActivationOp::tanh; break;
    default: return detail::fail(ErrorCode::unsupported,"Graph activation gradient is unavailable");
    }
    return cx::tensor::activation_backward(x,g,operation,default_max_bytes,stop);
}

Result<Tensor> softmax_backward(TensorView y, TensorView g, std::size_t axis, std::stop_token stop) {
    const auto& shape = y.layout.shape;
    if (axis >= shape.size()) return detail::fail(ErrorCode::invalid_axis, "Softmax axis is outside rank");
    auto result = Tensor::allocate(DType::f32, shape);
    if (!result) return std::unexpected(result.error());
    const auto width = shape[axis];
    if (!width) return std::move(*result);
    Shape outer = shape;
    outer.erase(outer.begin() + axis);
    auto count = elements(outer);
    if (!count) return std::unexpected(count.error());
    auto destination = result->view();
    for (std::size_t i = 0; i < *count; ++i) {
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
        auto base = index_from_linear(outer, i);
        auto first = read_f32(g, detail::axis_index(shape, axis, base, 0));
        if (!first) return std::unexpected(first.error());
        // Center upstream values before summation to preserve small differences.
        const double anchor = std::isfinite(*first) ? *first : 0;
        double mass = 0, weighted = 0;
        for (std::size_t k = 0; k < width; ++k) {
            auto index = detail::axis_index(shape, axis, base, k);
            auto probability = read_f32(y, index);
            if (!probability) return std::unexpected(probability.error());
            auto upstream = read_f32(g, index);
            if (!upstream) return std::unexpected(upstream.error());
            mass += *probability;
            weighted += static_cast<double>(*probability) * (static_cast<double>(*upstream) - anchor);
        }
        const double mean = weighted / mass;
        for (std::size_t k = 0; k < width; ++k) {
            auto index = detail::axis_index(shape, axis, base, k);
            auto probability = read_f32(y, index);
            if (!probability) return std::unexpected(probability.error());
            auto upstream = read_f32(g, index);
            if (!upstream) return std::unexpected(upstream.error());
            auto written = write_f32(destination, index, static_cast<float>(
                *probability * ((static_cast<double>(*upstream) - anchor) - mean)));
            if (!written) return std::unexpected(written.error());
        }
    }
    return std::move(*result);
}

Result<Tensor> normalization_backward(TensorView x, TensorView y, TensorView g,
                                      std::size_t axis, float epsilon, bool centered,
                                      std::stop_token stop) {
    for (auto view : {x, y, g}) {
        auto status = detail::f32_view(view);
        if (!status) return std::unexpected(status.error());
    }
    const auto& shape = x.layout.shape;
    if (y.layout.shape != shape || g.layout.shape != shape)
        return detail::fail(ErrorCode::incompatible_shape, "Normalization gradient shapes must match");
    if (axis >= shape.size())
        return detail::fail(ErrorCode::invalid_axis, "Normalization axis is outside rank");
    if (!std::isfinite(epsilon) || epsilon < 0)
        return detail::fail(ErrorCode::invalid_data, "Normalization epsilon must be finite and nonnegative");
    if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
    auto result = Tensor::allocate(DType::f32, shape);
    if (!result) return std::unexpected(result.error());
    const auto width = shape[axis];
    if (!width) return std::move(*result);
    Shape outer = shape;
    outer.erase(outer.begin() + axis);
    auto count = elements(outer);
    if (!count) return std::unexpected(count.error());
    auto destination = result->view();
    const double n = static_cast<double>(width);
    for (std::size_t i = 0; i < *count; ++i) {
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
        const auto base = index_from_linear(outer, i);
        double mean = 0, m2 = 0, squares = 0, sum_g = 0, sum_gy = 0;
        // Match the forward normalization's Welford variance and RMS reduction.
        for (std::size_t k = 0; k < width; ++k) {
            if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
            const auto index = detail::axis_index(shape, axis, base, k);
            auto value = read_f32(x, index);
            if (!value) return std::unexpected(value.error());
            auto normalized = read_f32(y, index);
            if (!normalized) return std::unexpected(normalized.error());
            auto upstream = read_f32(g, index);
            if (!upstream) return std::unexpected(upstream.error());
            const double v = *value;
            const double delta = v - mean;
            mean += delta / static_cast<double>(k + 1);
            m2 += delta * (v - mean);
            squares += v * v;
            sum_g += static_cast<double>(*upstream);
            sum_gy += static_cast<double>(*upstream) * static_cast<double>(*normalized);
        }
        const double inv = 1.0 / std::sqrt((centered ? m2 : squares) / n + epsilon);
        const double mean_g = sum_g / n;
        const double mean_gy = sum_gy / n;
        for (std::size_t k = 0; k < width; ++k) {
            if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
            const auto index = detail::axis_index(shape, axis, base, k);
            auto normalized = read_f32(y, index);
            if (!normalized) return std::unexpected(normalized.error());
            auto upstream = read_f32(g, index);
            if (!upstream) return std::unexpected(upstream.error());
            const double dx = inv * (static_cast<double>(*upstream) -
                (centered ? mean_g : 0.0) - static_cast<double>(*normalized) * mean_gy);
            auto written = write_f32(destination, index, static_cast<float>(dx));
            if (!written) return std::unexpected(written.error());
        }
    }
    return std::move(*result);
}
}

Result<std::vector<Tensor>> differentiate(const Graph& graph, std::span<const InputBinding> inputs,
    NodeId loss, std::span<const NodeId> wrt, std::stop_token stop) {
    return detail::guard([&]() -> Result<std::vector<Tensor>> {
        const auto nodes = graph.nodes();
        if (loss >= nodes.size()) return detail::fail(ErrorCode::graph, "Loss node is outside graph");
        if (nodes[loss].dtype != DType::f32 || !nodes[loss].shape.empty())
            return detail::fail(ErrorCode::invalid_shape, "Loss must be a scalar f32 node");
        for (auto id : wrt) {
            if (id >= nodes.size()) return detail::fail(ErrorCode::graph, "Gradient request node is outside graph");
            if (nodes[id].dtype != DType::f32) return detail::fail(ErrorCode::dtype, "Gradients require f32 nodes");
        }
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
        std::vector<bool> active(nodes.size(), false);
        active[loss] = true;
        for (std::size_t i = nodes.size(); i-- > 0;) if (active[i]) {
            for (auto id : nodes[i].inputs) {
                if (id >= i) return detail::fail(ErrorCode::graph, "Gradient graph is not topologically ordered");
                active[id] = true;
            }
        }
        std::vector<NodeId> requested;
        for (std::size_t i = 0; i < nodes.size(); ++i) if (active[i]) requested.push_back(static_cast<NodeId>(i));
        auto forward = graph.execute(inputs, requested, stop);
        if (!forward) return std::unexpected(forward.error());
        std::vector<const Tensor*> values(nodes.size(), nullptr);
        for (std::size_t i = 0; i < requested.size(); ++i) values[requested[i]] = &(*forward)[i];
        std::vector<std::optional<Tensor>> gradients(nodes.size());
        auto seed = full({}, 1);
        if (!seed) return std::unexpected(seed.error());
        gradients[loss].emplace(std::move(*seed));
        auto accumulate = [&](NodeId id, Tensor contribution) -> Result<void> {
            auto reduced = unbroadcast(contribution.view(), nodes[id].shape);
            if (!reduced) return std::unexpected(reduced.error());
            if (gradients[id]) {
                auto sum = binary(BinaryOp::add, gradients[id]->view(), reduced->view());
                if (!sum) return std::unexpected(sum.error());
                gradients[id].emplace(std::move(*sum));
            } else gradients[id].emplace(std::move(*reduced));
            return {};
        };
        for (std::size_t i = nodes.size(); i-- > 0;) {
            if (!gradients[i]) continue;
            if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
            const auto& node = nodes[i];
            if (node.op == GraphOp::input || node.op == GraphOp::constant) continue;
            if (node.op == GraphOp::sum || node.op == GraphOp::mean) {
                const auto input = node.inputs[0];
                auto contribution = reduction_backward(gradients[i]->view(), nodes[input].shape,
                                                       node.parameters, node.op == GraphOp::mean, stop);
                if (!contribution) return std::unexpected(contribution.error());
                auto status = accumulate(input, std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::max_pool2d || node.op == GraphOp::average_pool2d) {
                const auto input = node.inputs[0];
                auto contribution = node.op == GraphOp::max_pool2d
                    ? max_pool2d_backward(values[input]->view(), gradients[i]->view(), node.parameters.pooling, stop)
                    : average_pool2d_backward(values[input]->view(), gradients[i]->view(), node.parameters.pooling, stop);
                if (!contribution) return std::unexpected(contribution.error());
                auto status = accumulate(input, std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::transpose || node.op == GraphOp::reshape) {
                const auto input = node.inputs[0];
                auto gradient = gradients[i]->view();
                Shape inverse;
                if (node.op == GraphOp::transpose) {
                    inverse.resize(node.parameters.permutation.size());
                    for (std::size_t axis = 0; axis < inverse.size(); ++axis) inverse[node.parameters.permutation[axis]] = axis;
                }
                auto layout = node.op == GraphOp::transpose
                    ? transpose(gradient.layout, inverse)
                    : reshape(gradient.layout, nodes[input].shape);
                if (!layout) return std::unexpected(layout.error());
                auto contribution = pack(TensorView{std::move(*layout), gradient.storage});
                if (!contribution) return std::unexpected(contribution.error());
                auto status = accumulate(input, std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::conv2d) {
                const auto input = node.inputs[0], weights = node.inputs[1];
                auto result = conv2d_backward(values[input]->view(), values[weights]->view(), gradients[i]->view(),
                                              node.parameters.convolution, node.inputs.size() == 3, stop);
                if (!result) return std::unexpected(result.error());
                auto input_status = accumulate(input, std::move(result->input));
                if (!input_status) return std::unexpected(input_status.error());
                auto weight_status = accumulate(weights, std::move(result->weights));
                if (!weight_status) return std::unexpected(weight_status.error());
                if (node.inputs.size() == 3) {
                    if (!result->bias) return detail::fail(ErrorCode::graph, "Missing convolution bias gradient");
                    auto bias_status = accumulate(node.inputs[2], std::move(*result->bias));
                    if (!bias_status) return std::unexpected(bias_status.error());
                }
                continue;
            }
            if(node.op==GraphOp::conv_transpose2d) {
                auto result=conv_transpose2d_backward(values[node.inputs[0]]->view(),values[node.inputs[1]]->view(),
                    gradients[i]->view(),node.parameters.transposed_convolution,node.inputs.size()==3,stop);
                if(!result)return std::unexpected(result.error());
                if(auto s=accumulate(node.inputs[0],std::move(result->input));!s)return std::unexpected(s.error());
                if(auto s=accumulate(node.inputs[1],std::move(result->weights));!s)return std::unexpected(s.error());
                if(node.inputs.size()==3) {
                    if(!result->bias)return detail::fail(ErrorCode::graph,"Missing transposed convolution bias gradient");
                    if(auto s=accumulate(node.inputs[2],std::move(*result->bias));!s)return std::unexpected(s.error());
                }
                continue;
            }
            if(node.op==GraphOp::group_norm) {
                auto result=group_norm_backward(values[node.inputs[0]]->view(),gradients[i]->view(),
                    node.parameters.groups,values[node.inputs[1]]->view(),values[node.inputs[2]]->view(),
                    node.parameters.epsilon,stop);
                if(!result)return std::unexpected(result.error());
                if(auto s=accumulate(node.inputs[0],std::move(result->input_gradient));!s)return std::unexpected(s.error());
                if(auto s=accumulate(node.inputs[1],std::move(result->scale_gradient));!s)return std::unexpected(s.error());
                if(auto s=accumulate(node.inputs[2],std::move(result->bias_gradient));!s)return std::unexpected(s.error());
                continue;
            }
            if(node.op==GraphOp::dropout) {
                auto mask=dropout(values[node.inputs[0]]->view(),node.parameters.dropout_rate,node.parameters.seed,
                    node.parameters.training,DropoutOptions{default_max_bytes,stop});
                if(!mask)return std::unexpected(mask.error());
                auto result=dropout_backward(gradients[i]->view(),mask->mask.view(),
                    node.parameters.training?node.parameters.dropout_rate:0,DropoutOptions{default_max_bytes,stop});
                if(!result)return std::unexpected(result.error());
                if(auto s=accumulate(node.inputs[0],std::move(*result));!s)return std::unexpected(s.error());
                continue;
            }
            if (node.op == GraphOp::log_softmax) {
                auto result = log_softmax_backward(values[i]->view(), gradients[i]->view(),
                    *node.parameters.axis, default_max_bytes, stop);
                if (!result) return std::unexpected(result.error());
                if (auto status = accumulate(node.inputs[0], std::move(*result)); !status)
                    return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::batch_norm) {
                const auto x = values[node.inputs[0]]->view();
                const auto scale = values[node.inputs[1]]->view();
                const auto mean = values[node.inputs[3]]->view();
                const auto variance = values[node.inputs[4]]->view();
                const auto upstream = gradients[i]->view();
                auto result = batch_norm_inference_backward(x, upstream, scale, mean, variance,
                    node.parameters.epsilon, 1, stop);
                if (!result) return std::unexpected(result.error());

                auto dmean = Tensor::zeros(DType::f32, mean.shape());
                auto dvariance = Tensor::zeros(DType::f32, variance.shape());
                if (!dmean) return std::unexpected(dmean.error());
                if (!dvariance) return std::unexpected(dvariance.error());
                auto count = elements(x.shape());
                if (!count) return std::unexpected(count.error());
                std::vector<double> mean_sum(mean.shape()[0], 0), var_sum(variance.shape()[0], 0);
                for (std::size_t j = 0; j < *count; ++j) {
                    if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
                    auto index = index_from_linear(x.shape(), j);
                    const Shape channel{index[1]};
                    auto xv = read_f32(x, index);
                    auto g = read_f32(upstream, index);
                    auto gamma = read_f32(scale, channel);
                    auto mv = read_f32(mean, channel);
                    auto vv = read_f32(variance, channel);
                    if (!xv) return std::unexpected(xv.error());
                    if (!g) return std::unexpected(g.error());
                    if (!gamma) return std::unexpected(gamma.error());
                    if (!mv) return std::unexpected(mv.error());
                    if (!vv) return std::unexpected(vv.error());
                    const double denom = static_cast<double>(*vv) + node.parameters.epsilon;
                    const double inv = 1.0 / std::sqrt(denom);
                    const double dg = static_cast<double>(*g) * *gamma;
                    mean_sum[index[1]] -= dg * inv;
                    var_sum[index[1]] -= 0.5 * dg * (static_cast<double>(*xv) - *mv) * inv / denom;
                }
                for (std::size_t channel = 0; channel < mean_sum.size(); ++channel) {
                    if (!std::isfinite(mean_sum[channel]) ||
                        !std::isfinite(var_sum[channel]) ||
                        std::abs(mean_sum[channel]) > std::numeric_limits<float>::max() ||
                        std::abs(var_sum[channel]) > std::numeric_limits<float>::max())
                        return detail::fail(ErrorCode::overflow, "Batch normalization statistics gradient is outside finite f32");
                    const Shape index{channel};
                    auto sm = write_f32(dmean->view(), index, static_cast<float>(mean_sum[channel]));
                    if (!sm) return std::unexpected(sm.error());
                    auto sv = write_f32(dvariance->view(), index, static_cast<float>(var_sum[channel]));
                    if (!sv) return std::unexpected(sv.error());
                }
                if (auto status = accumulate(node.inputs[0], std::move(result->input_gradient)); !status)
                    return std::unexpected(status.error());
                if (auto status = accumulate(node.inputs[1], std::move(result->scale_gradient)); !status)
                    return std::unexpected(status.error());
                if (auto status = accumulate(node.inputs[2], std::move(result->bias_gradient)); !status)
                    return std::unexpected(status.error());
                if (auto status = accumulate(node.inputs[3], std::move(*dmean)); !status)
                    return std::unexpected(status.error());
                if (auto status = accumulate(node.inputs[4], std::move(*dvariance)); !status)
                    return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::tensordot) {
                if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
                auto result = tensordot_backward(values[node.inputs[0]]->view(), values[node.inputs[1]]->view(),
                    gradients[i]->view(), node.parameters.axes_a, node.parameters.axes_b);
                if (!result) return std::unexpected(result.error());
                if (auto status = accumulate(node.inputs[0], std::move(result->first)); !status)
                    return std::unexpected(status.error());
                if (auto status = accumulate(node.inputs[1], std::move(result->second)); !status)
                    return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::resize_nearest || node.op == GraphOp::resize_bilinear) {
                auto gradient = resize2d_backward(values[node.inputs[0]]->view(), gradients[i]->view(),
                    node.parameters.resize, node.op == GraphOp::resize_nearest ? Resize2dMethod::nearest :
                    Resize2dMethod::bilinear, default_max_bytes, stop);
                if (!gradient) return std::unexpected(gradient.error());
                if (auto status = accumulate(node.inputs[0], std::move(*gradient)); !status)
                    return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::layer_norm || node.op == GraphOp::rms_norm) {
                if (node.inputs.size() != 1) return detail::fail(ErrorCode::graph, "Invalid unary node");
                if (!node.parameters.axis)
                    return detail::fail(ErrorCode::invalid_axis, "Normalization axis is missing");
                const auto input = node.inputs[0];
                auto contribution = normalization_backward(values[input]->view(), values[i]->view(),
                    gradients[i]->view(), *node.parameters.axis, node.parameters.epsilon,
                    node.op == GraphOp::layer_norm, stop);
                if (!contribution) return std::unexpected(contribution.error());
                auto status = accumulate(input, std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::relu || node.op == GraphOp::sigmoid || node.op == GraphOp::tanh ||
                node.op == GraphOp::silu || node.op == GraphOp::gelu || node.op == GraphOp::softmax) {
                if (node.inputs.size() != 1) return detail::fail(ErrorCode::graph, "Invalid unary node");
                const auto input = node.inputs[0];
                if (node.op == GraphOp::softmax && !node.parameters.axis)
                    return detail::fail(ErrorCode::invalid_axis, "Softmax axis is missing");
                auto contribution = node.op == GraphOp::softmax
                    ? softmax_backward(values[i]->view(), gradients[i]->view(), *node.parameters.axis, stop)
                    : activation_backward(node.op, values[input]->view(), gradients[i]->view(), stop);
                if (!contribution) return std::unexpected(contribution.error());
                auto status = accumulate(input, std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op==GraphOp::multihead_attention) {
                if(node.inputs.size()!=3 && node.inputs.size()!=4)
                    return detail::fail(ErrorCode::graph,"Invalid attention graph inputs");
                const auto q=node.inputs[0],k=node.inputs[1],v=node.inputs[2];
                MultiheadAttentionBackwardOptions options;
                options.causal=node.parameters.causal;
                options.causal_offset=node.parameters.causal_offset;
                options.stop_token=stop;
                if(node.inputs.size()==4) {
                    options.additive_mask=values[node.inputs[3]]->view();
                    options.compute_mask_gradient=true;
                }
                auto result=multihead_attention_backward(values[q]->view(),values[k]->view(),
                                                         values[v]->view(),gradients[i]->view(),options);
                if(!result) return std::unexpected(result.error());
                auto q_status=accumulate(q,std::move(result->query));
                if(!q_status) return std::unexpected(q_status.error());
                auto k_status=accumulate(k,std::move(result->key));
                if(!k_status) return std::unexpected(k_status.error());
                auto v_status=accumulate(v,std::move(result->value));
                if(!v_status) return std::unexpected(v_status.error());
                if(node.inputs.size()==4) {
                    if(!result->additive_mask)
                        return detail::fail(ErrorCode::graph,"Missing attention mask gradient");
                    auto mask_status=accumulate(node.inputs[3],std::move(*result->additive_mask));
                    if(!mask_status) return std::unexpected(mask_status.error());
                }
                continue;
            }
            if (node.inputs.size() != 2)
                return detail::fail(ErrorCode::unsupported, "Derivative is unavailable for this graph operation");
            auto a = node.inputs[0], b = node.inputs[1];
            const TensorView av = values[a]->view(), bv = values[b]->view(), g = gradients[i]->view();
            Result<Tensor> ga = detail::fail(ErrorCode::unsupported, "Unsupported derivative");
            Result<Tensor> gb = detail::fail(ErrorCode::unsupported, "Unsupported derivative");
            switch (node.op) {
            case GraphOp::add: ga = gradients[i]->clone(); gb = gradients[i]->clone(); break;
            case GraphOp::sub: ga = gradients[i]->clone(); gb = unary(UnaryOp::neg, g); break;
            case GraphOp::mul: ga = binary(BinaryOp::mul, g, bv); gb = binary(BinaryOp::mul, g, av); break;
            case GraphOp::div: {
                ga = binary(BinaryOp::div, g, bv);
                auto square = binary(BinaryOp::mul, bv, bv);
                if (!square) return std::unexpected(square.error());
                auto numerator = binary(BinaryOp::mul, g, av);
                if (!numerator) return std::unexpected(numerator.error());
                auto quotient = binary(BinaryOp::div, numerator->view(), square->view());
                if (!quotient) return std::unexpected(quotient.error());
                gb = unary(UnaryOp::neg, quotient->view());
                break;
            }
            case GraphOp::matmul: {
                auto at = transposed_last(av), bt = transposed_last(bv);
                if (!at) return std::unexpected(at.error());
                if (!bt) return std::unexpected(bt.error());
                ga = matmul(g, *bt);
                gb = matmul(*at, g);
                break;
            }
            default: break;
            }
            if (!ga) return std::unexpected(ga.error());
            if (!gb) return std::unexpected(gb.error());
            auto left = accumulate(a, std::move(*ga));
            if (!left) return std::unexpected(left.error());
            auto right = accumulate(b, std::move(*gb));
            if (!right) return std::unexpected(right.error());
        }
        std::vector<Tensor> result;
        result.reserve(wrt.size());
        for (auto id : wrt) {
            auto value = gradients[id] ? gradients[id]->clone() : Tensor::allocate(DType::f32, nodes[id].shape);
            if (!value) return std::unexpected(value.error());
            result.push_back(std::move(*value));
        }
        return result;
    });
}
}
