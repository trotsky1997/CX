#include "pixel_shuffle.hpp"
#include "adaptive_pool.hpp"
#include "rope.hpp"
#include "scatter_reduce_backward.hpp"
#include "embedding_backward.hpp"
#include "gru_cell_backward.hpp"
// SPDX-License-Identifier: Apache-2.0
#include "autograd.hpp"
#include "multihead_attention_backward.hpp"
#include "activation_backward.hpp"
#include "log_softmax_backward.hpp"
#include "log_softmax.hpp"
#include "convolution_backward.hpp"
#include "convolution_transpose_backward.hpp"
#include "group_norm_backward.hpp"
#include "batch_norm_backward.hpp"
#include "resize2d_backward.hpp"
#include "tensordot_backward.hpp"
#include "dropout.hpp"
#include "pool_backward.hpp"
#include "ops.hpp"
#include "nn.hpp"
#include "index_ops.hpp"
#include "where.hpp"
#include "l2_norm_backward.hpp"
#include "cosine_similarity_backward.hpp"
#include "sort.hpp"
#include "loss.hpp"
#include "loss_more.hpp"
#include "masked_mse_loss.hpp"
#include "masked_huber_loss.hpp"
#include "label_smoothed_cross_entropy.hpp"
#include "cross_entropy_backward.hpp"
#include "tensor_masked_sequence_loss.hpp"
#include "matmul.hpp"
#include "cpu_detail.hpp"
#include <cmath>
#include <limits>
#include <numbers>
#include <map>

namespace cx::tensor {
namespace {
Result<Tensor> unbroadcast(TensorView expanded, const Shape& target, std::stop_token stop) {
    auto shape = broadcast_shape(expanded.layout.shape, target);
    if (!shape) return std::unexpected(shape.error());
    if (*shape != expanded.layout.shape)
        return detail::fail(ErrorCode::incompatible_shape, "Gradient cannot reduce to input shape");
    if (expanded.shape() == target) return pack(expanded);

    auto output = Tensor::allocate(DType::f32, target);
    if (!output) return std::unexpected(output.error());
    auto target_count = elements(target);
    if (!target_count) return std::unexpected(target_count.error());
    if (!*target_count) return std::move(*output);

    // Each target coordinate identifies one group of broadcasted source
    // values. Accumulate that group in double, matching CPU sum reduction.
    const auto rank = expanded.shape().size();
    const auto lead = rank - target.size();
    Shape group_shape(rank, 1);
    std::vector<bool> collapsed(rank, false);
    for (std::size_t d = 0; d < rank; ++d) {
        collapsed[d] = d < lead || target[d - lead] == 1;
        if (collapsed[d]) group_shape[d] = expanded.shape()[d];
    }
    auto group_count = elements(group_shape);
    if (!group_count) return std::unexpected(group_count.error());
    auto destination = output->view();
    for (std::size_t i = 0; i < *target_count; ++i) {
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
        auto target_index = index_from_linear(target, i);
        double sum = 0.0;
        for (std::size_t k = 0; k < *group_count; ++k) {
            if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
            auto source = index_from_linear(group_shape, k);
            for (std::size_t d = lead; d < rank; ++d)
                if (!collapsed[d]) source[d] = target_index[d - lead];
            auto value = read_f32(expanded, source);
            if (!value) return std::unexpected(value.error());
            sum += static_cast<double>(*value);
        }
        auto written = write_f32(destination, target_index, static_cast<float>(sum));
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

// Dot derivatives use one double accumulation per original operand coordinate.
// Never round each seeded product to F32 before reducing a broadcast group.
Result<std::pair<Tensor,Tensor>> dot_backward(TensorView left, TensorView right,
    TensorView gradient, const GraphParameters& parameters, std::stop_token stop) {
    auto shape = broadcast_shape(left.shape(), right.shape());
    if (!shape) return std::unexpected(shape.error());
    auto count = elements(*shape), nl = elements(left.shape()), nr = elements(right.shape());
    if (!count) return std::unexpected(count.error());
    if (!nl) return std::unexpected(nl.error());
    if (!nr) return std::unexpected(nr.error());
    auto dl = Tensor::allocate(DType::f32, left.shape());
    auto dr = Tensor::allocate(DType::f32, right.shape());
    if (!dl) return std::unexpected(dl.error());
    if (!dr) return std::unexpected(dr.error());
    std::vector<double> ls(*nl,0.0), rs(*nr,0.0);
    for (std::size_t i=0; i<*count; ++i) {
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
        auto index = index_from_linear(*shape,i);
        auto li = broadcast_index(index,left.shape()), ri = broadcast_index(index,right.shape());
        auto out = index;
        if (parameters.keep_dims) out[*parameters.axis]=0;
        else out.erase(out.begin()+*parameters.axis);
        auto a = read_f32(left,li), b = read_f32(right,ri), g = read_f32(gradient,out);
        if (!a) return std::unexpected(a.error());
        if (!b) return std::unexpected(b.error());
        if (!g) return std::unexpected(g.error());
        ls[detail::linear_index(left.shape(),li)] += static_cast<double>(*g) * *b;
        rs[detail::linear_index(right.shape(),ri)] += static_cast<double>(*g) * *a;
    }
    for (std::size_t i=0; i<*nl; ++i) {
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
        auto status = detail::linear(dl->view(),i,static_cast<float>(ls[i]));
        if (!status) return std::unexpected(status.error());
    }
    for (std::size_t i=0; i<*nr; ++i) {
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
        auto status = detail::linear(dr->view(),i,static_cast<float>(rs[i]));
        if (!status) return std::unexpected(status.error());
    }
    return std::pair<Tensor,Tensor>{std::move(*dl),std::move(*dr)};
}

// Use the double norm of each exact broadcast difference group, not a
// rounded/overflowed F32 forward result. L1 uses the signed difference
// subgradient (zero at equality), L2 the normalized difference.
// Reduce seeded derivatives directly into original operand coordinates.
Result<std::pair<Tensor,Tensor>> distance_backward(TensorView left, TensorView right,
    TensorView gradient, const GraphParameters& parameters, bool l1, std::stop_token stop) {
    auto shape = broadcast_shape(left.shape(),right.shape());
    if (!shape) return std::unexpected(shape.error());
    auto nl = elements(left.shape()), nr = elements(right.shape()), groups = elements(gradient.shape());
    if (!nl) return std::unexpected(nl.error());
    if (!nr) return std::unexpected(nr.error());
    if (!groups) return std::unexpected(groups.error());
    auto dl = Tensor::allocate(DType::f32,left.shape()), dr = Tensor::allocate(DType::f32,right.shape());
    if (!dl) return std::unexpected(dl.error());
    if (!dr) return std::unexpected(dr.error());
    std::vector<double> ls(*nl,0.0), rs(*nr,0.0);
    const auto axis = *parameters.axis;
    for (std::size_t group=0; group<*groups; ++group) {
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
        const auto out = index_from_linear(gradient.shape(),group);
        auto at = [&](std::size_t k) {
            if (!parameters.keep_dims) return detail::axis_index(*shape,axis,out,k);
            auto index=out;
            index[axis]=k;
            return index;
        };
        auto seed=read_f32(gradient,out);
        if (!seed) return std::unexpected(seed.error());
        double sum=0.0;
        for (std::size_t k=0;k<(*shape)[axis];++k) {
            if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
            auto index=at(k);
            auto a=read_f32(left,broadcast_index(index,left.shape()));
            auto b=read_f32(right,broadcast_index(index,right.shape()));
            if (!a) return std::unexpected(a.error());
            if (!b) return std::unexpected(b.error());
            const double diff=static_cast<double>(*a)-*b;
            sum+=l1 ? std::abs(diff) : diff*diff;
        }
        const double norm=l1 ? sum : std::sqrt(sum);
        for (std::size_t k=0;k<(*shape)[axis];++k) {
            if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
            auto index=at(k);
            auto li=broadcast_index(index,left.shape()), ri=broadcast_index(index,right.shape());
            auto a=read_f32(left,li), b=read_f32(right,ri);
            if (!a) return std::unexpected(a.error());
            if (!b) return std::unexpected(b.error());
            const double diff=static_cast<double>(*a)-*b;
            const double unit=l1 ? (diff>0 ? 1.0 : diff<0 ? -1.0 : 0.0)
                : norm==0.0 ? 0.0 : diff/norm;
            const double derivative=std::isnan(norm)||std::isnan(*seed)
                ? std::numeric_limits<double>::quiet_NaN()
                : (l1 ? unit==0.0 : norm==0.0) ? 0.0 : static_cast<double>(*seed)*unit;
            ls[detail::linear_index(left.shape(),li)] += derivative;
            rs[detail::linear_index(right.shape(),ri)] -= derivative;
        }
    }
    for (std::size_t i=0;i<*nl;++i) {
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
        auto status=detail::linear(dl->view(),i,static_cast<float>(ls[i]));
        if (!status) return std::unexpected(status.error());
    }
    for (std::size_t i=0;i<*nr;++i) {
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
        auto status=detail::linear(dr->view(),i,static_cast<float>(rs[i]));
        if (!status) return std::unexpected(status.error());
    }
    return std::pair<Tensor,Tensor>{std::move(*dl),std::move(*dr)};
}

// Route each group's gradient equally to all elements matching its saved
// extremum. A NaN reduction group has no defined extremum, so all its
// contributions are NaN; independent groups continue normally.
Result<Tensor> extremum_reduction_backward(TensorView x, TensorView y, TensorView g,
                                            const GraphParameters& parameters, std::stop_token stop) {
    const auto& shape = x.shape();
    auto result = Tensor::allocate(DType::f32, shape);
    if (!result) return std::unexpected(result.error());
    auto source_count = elements(shape), groups = elements(y.shape());
    if (!source_count) return std::unexpected(source_count.error());
    if (!groups) return std::unexpected(groups.error());
    const auto width = parameters.axis ? shape[*parameters.axis] : *source_count;
    auto dest = result->view();
    for (std::size_t group = 0; group < *groups; ++group) {
        const auto out = index_from_linear(y.shape(), group);
        auto at = [&](std::size_t k) {
            if (!parameters.axis) return index_from_linear(shape, k);
            if (!parameters.keep_dims) return detail::axis_index(shape, *parameters.axis, out, k);
            auto index = out;
            index[*parameters.axis] = k;
            return index;
        };
        auto value = read_f32(y, out);
        if (!value) return std::unexpected(value.error());
        auto seed = read_f32(g, out);
        if (!seed) return std::unexpected(seed.error());
        std::size_t matches = 0;
        if (!std::isnan(*value)) {
            for (std::size_t k = 0; k < width; ++k) {
                if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
                auto v = read_f32(x, at(k));
                if (!v) return std::unexpected(v.error());
                if (*v == *value) ++matches;
            }
            if (!matches) return detail::fail(ErrorCode::graph, "Saved extremum has no matching input");
        }
        for (std::size_t k = 0; k < width; ++k) {
            if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
            const auto index = at(k);
            auto v = read_f32(x, index);
            if (!v) return std::unexpected(v.error());
            const float gradient = std::isnan(*value) ? std::numeric_limits<float>::quiet_NaN()
                : *v == *value ? static_cast<float>(static_cast<double>(*seed) / matches) : 0.0f;
            auto status = write_f32(dest, index, gradient);
            if (!status) return std::unexpected(status.error());
        }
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

Result<std::pair<Tensor, Tensor>> extremum_backward(TensorView a, TensorView b,
    TensorView g, bool maximum, std::stop_token stop) {
    const auto& shape = g.shape();
    auto left = Tensor::allocate(DType::f32, shape);
    if (!left) return std::unexpected(left.error());
    auto right = Tensor::allocate(DType::f32, shape);
    if (!right) return std::unexpected(right.error());
    auto count = elements(shape);
    if (!count) return std::unexpected(count.error());
    auto lhs = left->view(), rhs = right->view();
    for (std::size_t i = 0; i < *count; ++i) {
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
        const auto index = index_from_linear(shape, i);
        auto x = read_f32(a, broadcast_index(index, a.shape()));
        if (!x) return std::unexpected(x.error());
        auto y = read_f32(b, broadcast_index(index, b.shape()));
        if (!y) return std::unexpected(y.error());
        auto upstream = read_f32(g, index);
        if (!upstream) return std::unexpected(upstream.error());
        float dx = 0.0f, dy = 0.0f;
        if (std::isnan(*x) || std::isnan(*y)) {
            dx = dy = std::numeric_limits<float>::quiet_NaN();
        } else if (maximum ? *x > *y : *x < *y) {
            dx = *upstream;
        } else if (maximum ? *y > *x : *y < *x) {
            dy = *upstream;
        } else {
            // Equal extrema share the upstream gradient symmetrically.
            dx = dy = *upstream * 0.5f;
        }
        auto lstatus = write_f32(lhs, index, dx);
        if (!lstatus) return std::unexpected(lstatus.error());
        auto rstatus = write_f32(rhs, index, dy);
        if (!rstatus) return std::unexpected(rstatus.error());
    }
    return std::pair<Tensor, Tensor>{std::move(*left), std::move(*right)};
}

Result<Tensor> logarithm_backward(TensorView x, TensorView g, std::stop_token stop, bool shifted = false) {
    auto out = Tensor::allocate(DType::f32, x.shape());
    if (!out) return std::unexpected(out.error());
    auto count = elements(x.shape());
    if (!count) return std::unexpected(count.error());
    auto destination = out->view();
    for (std::size_t i = 0; i < *count; ++i) {
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
        auto input = detail::linear(x, i);
        if (!input) return std::unexpected(input.error());
        auto seed = detail::linear(g, i);
        if (!seed) return std::unexpected(seed.error());
        // Real-domain boundary: log(x) permits x >= 0, log1p(x) permits x >= -1.
        // Preserve original log division semantics; use a double shifted
        // denominator so log1p avoids rounding 1+x before division.
        const float value = shifted
            ? (*input < -1.0f ? std::numeric_limits<float>::quiet_NaN()
                : static_cast<float>(static_cast<double>(*seed) / (1.0 + static_cast<double>(*input))))
            : (*input < 0.0f ? std::numeric_limits<float>::quiet_NaN() : *seed / *input);
        auto status = detail::linear(destination, i, value);
        if (!status) return std::unexpected(status.error());
    }
    return std::move(*out);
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
        double mean = 0, m2 = 0, squares = 0, sum_g = 0;
        // Match the forward normalization's Welford variance and RMS reduction.
        for (std::size_t k = 0; k < width; ++k) {
            if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
            const auto index = detail::axis_index(shape, axis, base, k);
            auto value = read_f32(x, index);
            if (!value) return std::unexpected(value.error());
            auto upstream = read_f32(g, index);
            if (!upstream) return std::unexpected(upstream.error());
            const double v = *value;
            const double delta = v - mean;
            mean += delta / static_cast<double>(k + 1);
            m2 += delta * (v - mean);
            squares += v * v;
            sum_g += static_cast<double>(*upstream);
        }
        const double inv = 1.0 / std::sqrt((centered ? m2 : squares) / n + epsilon);
        const double mean_g = sum_g / n;
        // The forward output is rounded to F32. Using that rounded
        // normalized y for a high-magnitude VJP can leave a spurious
        // radial gradient even when epsilon=0 and the derivative is zero.
        // Recompute the centered/raw input projection in double.
        double projection = 0;
        for (std::size_t k=0;k<width;++k) {
            if(stop.stop_requested())return detail::fail(ErrorCode::cancelled,"Differentiation cancelled");
            const auto index=detail::axis_index(shape,axis,base,k);
            auto value=read_f32(x,index);if(!value)return std::unexpected(value.error());
            auto upstream=read_f32(g,index);if(!upstream)return std::unexpected(upstream.error());
            projection+=static_cast<double>(*upstream)*(static_cast<double>(*value)-(centered?mean:0.0));
        }
        const double projection_scale=projection/n*inv*inv;
        for (std::size_t k = 0; k < width; ++k) {
            if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
            const auto index = detail::axis_index(shape, axis, base, k);
            auto value = read_f32(x, index);
            if (!value) return std::unexpected(value.error());
            auto upstream = read_f32(g, index);
            if (!upstream) return std::unexpected(upstream.error());
            const double dx = inv * (static_cast<double>(*upstream) -
                (centered ? mean_g : 0.0) -
                (static_cast<double>(*value)-(centered?mean:0.0))*projection_scale);
            auto written = write_f32(destination, index, static_cast<float>(dx));
            if (!written) return std::unexpected(written.error());
        }
    }
    return std::move(*result);
}
}

static Result<std::vector<Tensor>> differentiate_impl(const Graph& graph,
    std::span<const InputBinding> inputs, NodeId loss, const TensorView* upstream,
    std::span<const NodeId> wrt, std::stop_token stop) {
    return detail::guard([&]() -> Result<std::vector<Tensor>> {
        const auto nodes = graph.nodes();
        if (loss >= nodes.size()) return detail::fail(ErrorCode::graph, "Loss node is outside graph");
        if (!upstream && (nodes[loss].dtype != DType::f32 || !nodes[loss].shape.empty()))
            return detail::fail(ErrorCode::invalid_shape, "Loss must be a scalar f32 node");
        if (upstream) {
            if (nodes[loss].dtype != DType::f32 || upstream->dtype() != DType::f32)
                return detail::fail(ErrorCode::dtype, "Seeded differentiation requires f32 output and seed");
            if (upstream->shape() != nodes[loss].shape)
                return detail::fail(ErrorCode::incompatible_shape, "Gradient seed must match output shape");
            if (auto status = detail::view_status(*upstream); !status)
                return std::unexpected(status.error());
        }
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
        auto seed = upstream ? pack(*upstream) : full({}, 1);
        if (!seed) return std::unexpected(seed.error());
        gradients[loss].emplace(std::move(*seed));
        auto accumulate = [&](NodeId id, Tensor contribution) -> Result<void> {
            auto reduced = unbroadcast(contribution.view(), nodes[id].shape, stop);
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
            if (node.op == GraphOp::where) {
                const auto mask = values[node.inputs[0]]->view();
                const auto upstream = gradients[i]->view();
                auto zero = full({}, 0.0f);
                if (!zero) return std::unexpected(zero.error());
                // Select values, rather than multiplying by a mask: a NaN in
                // one selected branch must not contaminate the other.
                auto yes = where(mask, upstream, zero->view(), default_max_bytes);
                if (!yes) return std::unexpected(yes.error());
                auto no = where(mask, zero->view(), upstream, default_max_bytes);
                if (!no) return std::unexpected(no.error());
                auto true_status = accumulate(node.inputs[1], std::move(*yes));
                if (!true_status) return std::unexpected(true_status.error());
                auto false_status = accumulate(node.inputs[2], std::move(*no));
                if (!false_status) return std::unexpected(false_status.error());
                continue;
            }
            if (node.op == GraphOp::slice_assign) {
                const auto base = node.inputs[0], values = node.inputs[1];
                auto base_gradient = gradients[i]->clone();
                if (!base_gradient) return std::unexpected(base_gradient.error());
                const auto& shape = nodes[values].shape;
                auto value_gradient = Tensor::allocate(DType::f32, shape);
                if (!value_gradient) return std::unexpected(value_gradient.error());
                auto count = elements(shape);
                if (!count) return std::unexpected(count.error());
                const auto axis = *node.parameters.axis;
                auto base_view = base_gradient->view(), value_view = value_gradient->view();
                const auto upstream = gradients[i]->view();
                for (std::size_t k = 0; k < *count; ++k) {
                    if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
                    auto index = index_from_linear(shape, k);
                    auto target = index;
                    target[axis] = node.parameters.slice_first + index[axis] * node.parameters.slice_step;
                    auto seed = read_f32(upstream, target);
                    if (!seed) return std::unexpected(seed.error());
                    auto first = write_f32(base_view, target, 0.0f);
                    if (!first) return std::unexpected(first.error());
                    auto second = write_f32(value_view, index, *seed);
                    if (!second) return std::unexpected(second.error());
                }
                auto a = accumulate(base, std::move(*base_gradient));
                if (!a) return std::unexpected(a.error());
                auto b = accumulate(values, std::move(*value_gradient));
                if (!b) return std::unexpected(b.error());
                continue;
            }
            if (node.op == GraphOp::scatter_mean || node.op == GraphOp::scatter_sum) {
                const auto base = node.inputs[0], updates = node.inputs[1];
                auto contributions = scatter_reduce_backward(values[base]->view(), *node.parameters.axis,
                    Indices{{node.parameters.selected_indices.size()}, node.parameters.selected_indices},
                    values[updates]->view(), gradients[i]->view(),
                    node.op == GraphOp::scatter_mean ? ScatterBackwardOp::mean : ScatterBackwardOp::sum,
                    node.parameters.scatter_include_base);
                if (!contributions) return std::unexpected(contributions.error());
                auto first = accumulate(base, std::move(*contributions->base));
                if (!first) return std::unexpected(first.error());
                auto second = accumulate(updates, std::move(*contributions->updates));
                if (!second) return std::unexpected(second.error());
                continue;
            }
            if (node.op == GraphOp::scatter_add) {
                const auto base = node.inputs[0], updates = node.inputs[1];
                auto base_gradient = gradients[i]->clone();
                if (!base_gradient) return std::unexpected(base_gradient.error());
                auto update_gradient = index_select(gradients[i]->view(), *node.parameters.axis,
                                                    node.parameters.selected_indices);
                if (!update_gradient) return std::unexpected(update_gradient.error());
                auto first = accumulate(base, std::move(*base_gradient));
                if (!first) return std::unexpected(first.error());
                auto second = accumulate(updates, std::move(*update_gradient));
                if (!second) return std::unexpected(second.error());
                continue;
            }
            if (node.op == GraphOp::embedding) {
                const auto table = node.inputs[0];
                auto contribution = embedding_backward(
                    Indices{node.parameters.embedding_indices_shape, node.parameters.selected_indices},
                    gradients[i]->view(), nodes[table].shape[0], node.parameters.embedding_padding_idx);
                if (!contribution) return std::unexpected(contribution.error());
                auto status = accumulate(table, std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::gather) {
                const auto input = node.inputs[0];
                auto contribution = Tensor::allocate(DType::f32, nodes[input].shape);
                if (!contribution) return std::unexpected(contribution.error());
                const auto upstream = gradients[i]->view();
                auto count = elements(upstream.shape());
                if (!count) return std::unexpected(count.error());
                const auto axis = *node.parameters.axis;
                auto dest = contribution->view();
                const auto& source_shape = nodes[input].shape;
                // Gather lists may address different source elements for every
                // output coordinate. Sum only touched linear source positions
                // in double, preserving logical occurrence order per target.
                std::map<std::size_t, double> sums;
                for (std::size_t k = 0; k < *count; ++k) {
                    if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
                    auto index = index_from_linear(upstream.shape(), k);
                    auto target = index;
                    target[axis] = static_cast<std::size_t>(node.parameters.selected_indices[k]);
                    auto seed = read_f32(upstream, index);
                    if (!seed) return std::unexpected(seed.error());
                    sums[detail::linear_index(source_shape, target)] += static_cast<double>(*seed);
                }
                for (const auto& [position, sum] : sums) {
                    if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
                    auto written = detail::linear(dest, position, static_cast<float>(sum));
                    if (!written) return std::unexpected(written.error());
                }
                auto status = accumulate(input, std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::index_select) {
                const auto input = node.inputs[0];
                const auto& shape = nodes[input].shape;
                const auto axis = *node.parameters.axis;
                auto contribution = Tensor::allocate(DType::f32, shape);
                if (!contribution) return std::unexpected(contribution.error());
                const auto upstream = gradients[i]->view();
                // Group repeated selections by their original axis coordinate.
                // Keep logical occurrence order within each group, accumulate in
                // double and convert once so small terms survive cancellation.
                std::map<std::size_t, std::vector<std::size_t>> positions;
                for (std::size_t k = 0; k < node.parameters.selected_indices.size(); ++k) {
                    if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
                    positions[static_cast<std::size_t>(node.parameters.selected_indices[k])].push_back(k);
                }
                Shape outer = shape;
                outer[axis] = 1;
                auto outer_count = elements(outer);
                if (!outer_count) return std::unexpected(outer_count.error());
                auto dest = contribution->view();
                for (std::size_t k = 0; !positions.empty() && k < *outer_count; ++k) {
                    auto index = index_from_linear(outer, k);
                    for (const auto& [target_axis, group] : positions) {
                        double sum = 0.0;
                        for (auto pos : group) {
                            if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
                            index[axis] = pos;
                            auto value = read_f32(upstream, index);
                            if (!value) return std::unexpected(value.error());
                            sum += static_cast<double>(*value);
                        }
                        index[axis] = target_axis;
                        auto written = write_f32(dest, index, static_cast<float>(sum));
                        if (!written) return std::unexpected(written.error());
                    }
                }
                auto status = accumulate(input, std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::broadcast_to) {
                const auto input = node.inputs[0];
                // Existing accumulate performs the reverse broadcast reduction
                // into the input's original shape, including empty targets.
                auto contribution = gradients[i]->clone();
                if (!contribution) return std::unexpected(contribution.error());
                auto status = accumulate(input, std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::repeat_interleave) {
                const auto input = node.inputs[0];
                const auto& shape = nodes[input].shape;
                const auto axis = *node.parameters.axis;
                const auto& counts = node.parameters.repeat_counts;
                auto contribution = Tensor::allocate(DType::f32, shape);
                if (!contribution) return std::unexpected(contribution.error());
                auto n = elements(shape);
                if (!n) return std::unexpected(n.error());
                std::vector<std::size_t> starts;
                starts.reserve(counts.size());
                std::size_t offset = 0;
                for (auto count : counts) {
                    if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
                    starts.push_back(offset);
                    offset += count;
                }
                const auto g = gradients[i]->view();
                auto dest = contribution->view();
                for (std::size_t k = 0; k < *n; ++k) {
                    if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
                    auto index = index_from_linear(shape, k);
                    auto source = index;
                    const auto slice = index[axis];
                    double sum = 0.0;
                    for (std::size_t r = 0; r < counts[slice]; ++r) {
                        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
                        source[axis] = starts[slice] + r;
                        auto scalar = read_f32(g, source);
                        if (!scalar) return std::unexpected(scalar.error());
                        sum += *scalar;
                    }
                    auto written = write_f32(dest, index, static_cast<float>(sum));
                    if (!written) return std::unexpected(written.error());
                }
                auto status = accumulate(input, std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::tile) {
                const auto input = node.inputs[0];
                const auto& shape = nodes[input].shape;
                auto contribution = Tensor::allocate(DType::f32, shape);
                if (!contribution) return std::unexpected(contribution.error());
                const auto g = gradients[i]->view();
                auto count = elements(shape);
                if (!count) return std::unexpected(count.error());
                auto dest = contribution->view();
                if (*count) {
                    const auto& repetitions = node.parameters.tile_repetitions;
                    auto copies = elements(repetitions);
                    if (!copies) return std::unexpected(copies.error());
                    for (std::size_t k = 0; k < *count; ++k) {
                        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
                        const auto target = index_from_linear(shape, k);
                        double sum = 0.0;
                        for (std::size_t j = 0; j < *copies; ++j) {
                            if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
                            auto source = index_from_linear(repetitions, j);
                            for (std::size_t d = 0; d < source.size(); ++d)
                                source[d] = source[d] * shape[d] + target[d];
                            auto scalar = read_f32(g, source);
                            if (!scalar) return std::unexpected(scalar.error());
                            sum += static_cast<double>(*scalar);
                        }
                        auto written = write_f32(dest, target, static_cast<float>(sum));
                        if (!written) return std::unexpected(written.error());
                    }
                }
                auto status = accumulate(input, std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::slice) {
                const auto input = node.inputs[0];
                auto contribution = Tensor::allocate(DType::f32, nodes[input].shape);
                if (!contribution) return std::unexpected(contribution.error());
                const auto g = gradients[i]->view();
                auto count = elements(g.shape());
                if (!count) return std::unexpected(count.error());
                const auto axis = *node.parameters.axis;
                auto dest = contribution->view();
                for (std::size_t k = 0; k < *count; ++k) {
                    if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
                    auto index = index_from_linear(g.shape(), k);
                    auto target = index;
                    // Graph construction already bounded selected indices by
                    // the valid half-open source range.
                    target[axis] = node.parameters.slice_first + index[axis] * node.parameters.slice_step;
                    auto scalar = read_f32(g, index);
                    if (!scalar) return std::unexpected(scalar.error());
                    auto written = write_f32(dest, target, *scalar);
                    if (!written) return std::unexpected(written.error());
                }
                auto status = accumulate(input, std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::pad) {
                const auto input = node.inputs[0];
                const auto& shape = nodes[input].shape;
                auto contribution = Tensor::allocate(DType::f32, shape);
                if (!contribution) return std::unexpected(contribution.error());
                auto count = elements(shape);
                if (!count) return std::unexpected(count.error());
                const auto upstream = gradients[i]->view();
                auto dest = contribution->view();
                for (std::size_t k = 0; k < *count; ++k) {
                    if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
                    auto index = index_from_linear(shape, k);
                    auto source = index;
                    for (std::size_t d = 0; d < source.size(); ++d)
                        source[d] += node.parameters.padding_before[d];
                    auto scalar = read_f32(upstream, source);
                    if (!scalar) return std::unexpected(scalar.error());
                    auto written = write_f32(dest, index, *scalar);
                    if (!written) return std::unexpected(written.error());
                }
                auto status = accumulate(input, std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::concatenate || node.op == GraphOp::stack) {
                const auto axis = *node.parameters.axis;
                std::size_t offset = 0;
                const auto upstream = gradients[i]->view();
                for (auto input : node.inputs) {
                    const auto& shape = nodes[input].shape;
                    auto contribution = Tensor::allocate(DType::f32, shape);
                    if (!contribution) return std::unexpected(contribution.error());
                    auto count = elements(shape);
                    if (!count) return std::unexpected(count.error());
                    auto dest = contribution->view();
                    for (std::size_t k = 0; k < *count; ++k) {
                        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
                        auto index = index_from_linear(shape, k);
                        auto source = index;
                        if (node.op == GraphOp::stack)
                            source.insert(source.begin() + axis, offset);
                        else source[axis] += offset;
                        auto scalar = read_f32(upstream, source);
                        if (!scalar) return std::unexpected(scalar.error());
                        auto written = write_f32(dest, index, *scalar);
                        if (!written) return std::unexpected(written.error());
                    }
                    auto status = accumulate(input, std::move(*contribution));
                    if (!status) return std::unexpected(status.error());
                    offset += node.op == GraphOp::stack ? 1 : shape[axis];
                }
                continue;
            }
            if (node.op == GraphOp::cross_entropy) {
                const auto input = node.inputs[0];
                CrossEntropyOptions options;
                options.ignored_id = node.parameters.ignored_class_id;
                if (node.parameters.class_empty_zero) options.empty_policy = EmptyLossPolicy::zero;
                auto seed = read_f32(gradients[i]->view(), Shape{});
                if (!seed) return std::unexpected(seed.error());
                auto contribution = cross_entropy_backward(values[input]->view(),
                    node.parameters.cross_entropy_labels, *seed, options);
                if (!contribution) return std::unexpected(contribution.error());
                if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
                auto status = accumulate(input, std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::negative_log_likelihood) {
                const auto input = node.inputs[0];
                const auto source = values[input]->view();
                NegativeLogLikelihoodOptions options;
                options.ignored_id = node.parameters.ignored_class_id;
                if (node.parameters.class_empty_zero)
                    options.empty_policy = EmptyNegativeLogLikelihoodPolicy::zero;
                auto loss = negative_log_likelihood(source, node.parameters.nll_labels, options);
                if (!loss) return std::unexpected(loss.error());
                auto seed = read_f32(gradients[i]->view(), Shape{});
                if (!seed) return std::unexpected(seed.error());
                auto contribution = Tensor::zeros(DType::f32, source.shape());
                if (!contribution) return std::unexpected(contribution.error());
                // Only selected classes have a derivative. Do not multiply
                // zero entries by a nonfinite upstream seed.
                for (std::size_t row = 0; row < node.parameters.nll_labels.size(); ++row) {
                    if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
                    const auto label = node.parameters.nll_labels[row];
                    if (options.ignored_id && label == *options.ignored_id) continue;
                    const Shape index{row,label};
                    auto grad = read_f32(loss->gradient.view(), index);
                    if (!grad) return std::unexpected(grad.error());
                    auto written = write_f32(contribution->view(), index, *seed * *grad);
                    if (!written) return std::unexpected(written.error());
                }
                auto status = accumulate(input, std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::masked_sequence_cross_entropy) {
                const auto logits = node.inputs[0], mask_id = node.inputs[1];
                const auto source = values[logits]->view();
                const Shape outer{source.shape()[0], source.shape()[1]};
                auto mask = sequence_mask_values(values[mask_id]->view(), outer);
                if (!mask) return std::unexpected(mask.error());
                CrossEntropyOptions options;
                options.ignored_id = node.parameters.ignored_class_id;
                if (node.parameters.class_empty_zero) options.empty_policy = EmptyLossPolicy::zero;
                auto loss = masked_sequence_cross_entropy(source, node.parameters.sequence_labels, *mask, options);
                if (!loss) return std::unexpected(loss.error());
                auto seed = read_f32(gradients[i]->view(), Shape{});
                if (!seed) return std::unexpected(seed.error());
                auto contribution = scale(loss->gradient.view(), *seed);
                if (!contribution) return std::unexpected(contribution.error());
                // Masked or ignored positions have exact zero VJP, even at a
                // nonfinite upstream seed; the U8 mask has no derivative.
                for (std::size_t row = 0; row < mask->size(); ++row) {
                    if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
                    if ((*mask)[row] && (!options.ignored_id || node.parameters.sequence_labels[row] != *options.ignored_id))
                        continue;
                    for (std::size_t c = 0; c < source.shape()[2]; ++c) {
                        auto status = detail::linear(contribution->view(), row * source.shape()[2] + c, 0.0f);
                        if (!status) return std::unexpected(status.error());
                    }
                }
                auto status = accumulate(logits, std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::label_smoothed_cross_entropy) {
                const auto logits = node.inputs[0];
                LabelSmoothedCrossEntropyOptions options;
                options.class_axis = *node.parameters.axis;
                options.smoothing = node.parameters.label_smoothing;
                options.cross_entropy.ignored_id = node.parameters.ignored_class_id;
                if (node.parameters.class_empty_zero) options.cross_entropy.empty_policy = EmptyLossPolicy::zero;
                options.stop = stop;
                auto loss = label_smoothed_cross_entropy(values[logits]->view(), node.parameters.class_targets, options);
                if (!loss) return std::unexpected(loss.error());
                auto seed = read_f32(gradients[i]->view(), Shape{});
                if (!seed) return std::unexpected(seed.error());
                auto contribution = scale(loss->gradient.view(), *seed);
                if (!contribution) return std::unexpected(contribution.error());
                // Excluded rows have no derivative, even for nonfinite seeds.
                const auto axis = *node.parameters.axis;
                const auto& shape = nodes[logits].shape;
                Shape outer = shape;
                outer.erase(outer.begin() + axis);
                for (std::size_t row = 0; row < node.parameters.class_targets.size(); ++row) {
                    if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
                    const auto target = node.parameters.class_targets[row];
                    if (target && target != node.parameters.ignored_class_id) continue;
                    auto index = index_from_linear(outer, row);
                    for (std::size_t c = 0; c < shape[axis]; ++c) {
                        auto status = write_f32(contribution->view(), detail::axis_index(shape, axis, index, c), 0.0f);
                        if (!status) return std::unexpected(status.error());
                    }
                }
                auto status = accumulate(logits, std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::masked_mean_squared_error || node.op == GraphOp::masked_huber_loss) {
                const auto prediction=node.inputs[0], target=node.inputs[1], mask=node.inputs[2];
                MeanLossOptions options;
                if (node.parameters.masked_empty_zero) options.empty_policy=EmptyLossPolicy::zero;
                auto loss=node.op == GraphOp::masked_mean_squared_error
                    ? masked_mean_squared_error(values[prediction]->view(),values[target]->view(),
                        values[mask]->view(),options)
                    : masked_huber_loss(values[prediction]->view(),values[target]->view(),
                        values[mask]->view(),node.parameters.huber_delta,options);
                if (!loss) return std::unexpected(loss.error());
                auto seed=read_f32(gradients[i]->view(),Shape{});
                if (!seed) return std::unexpected(seed.error());
                auto gp=scale(loss->gradient.view(),*seed);
                if (!gp) return std::unexpected(gp.error());
                // Keep the excluded coordinates exactly zero even for a
                // nonfinite upstream seed; no derivative crosses the mask.
                auto count=elements(nodes[prediction].shape);
                if (!count) return std::unexpected(count.error());
                const auto mask_view=values[mask]->view();
                for (std::size_t k=0;k<*count;++k) {
                    if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled,"Differentiation cancelled");
                    auto index=index_from_linear(nodes[prediction].shape,k);
                    auto offset=locate(mask_view.layout,index,mask_view.storage.size());
                    if (!offset) return std::unexpected(offset.error());
                    if (mask_view.storage[*offset]==std::byte{0}) {
                        auto status=write_f32(gp->view(),index,0.0f);
                        if (!status) return std::unexpected(status.error());
                    }
                }
                auto gt=unary(UnaryOp::neg,gp->view());
                if (!gt) return std::unexpected(gt.error());
                auto status=accumulate(prediction,std::move(*gp));
                if (!status) return std::unexpected(status.error());
                status=accumulate(target,std::move(*gt));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::mean_squared_error || node.op == GraphOp::mean_huber_loss ||
                node.op == GraphOp::mean_bce_with_logits || node.op == GraphOp::mean_absolute_error) {
                const auto prediction = node.inputs[0], target = node.inputs[1];
                auto loss = node.op == GraphOp::mean_squared_error
                    ? mean_squared_error(values[prediction]->view(), values[target]->view())
                    : node.op == GraphOp::mean_huber_loss
                        ? mean_huber_loss(values[prediction]->view(), values[target]->view(), node.parameters.huber_delta)
                        : node.op == GraphOp::mean_bce_with_logits
                            ? mean_bce_with_logits(values[prediction]->view(), values[target]->view())
                            : mean_absolute_error(values[prediction]->view(), values[target]->view());
                if (!loss) return std::unexpected(loss.error());
                auto seed = read_f32(gradients[i]->view(),Shape{});
                if (!seed) return std::unexpected(seed.error());
                auto gp = scale(loss->gradient.view(),*seed);
                if (!gp) return std::unexpected(gp.error());
                Result<Tensor> gt = detail::fail(ErrorCode::graph, "Loss target gradient unavailable");
                if (node.op == GraphOp::mean_bce_with_logits) {
                    // BCE is affine in target: d loss/d target = -logit/N.
                    const auto logits = values[prediction]->view();
                    auto count = elements(logits.shape());
                    if (!count) return std::unexpected(count.error());
                    gt = Tensor::allocate(DType::f32, logits.shape());
                    if (!gt) return std::unexpected(gt.error());
                    for (std::size_t k=0; k<*count; ++k) {
                        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
                        auto index = index_from_linear(logits.shape(),k);
                        auto logit = read_f32(logits,index);
                        if (!logit) return std::unexpected(logit.error());
                        const auto derivative = -static_cast<double>(*logit) / static_cast<double>(*count)
                            * static_cast<double>(*seed);
                        auto status = write_f32(gt->view(),index,static_cast<float>(derivative));
                        if (!status) return std::unexpected(status.error());
                    }
                } else gt = unary(UnaryOp::neg,gp->view());
                if (!gt) return std::unexpected(gt.error());
                auto status = accumulate(prediction,std::move(*gp));
                if (!status) return std::unexpected(status.error());
                status = accumulate(target,std::move(*gt));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::sort_values || node.op == GraphOp::top_k_values) {
                const auto input = node.inputs[0];
                auto sorted = node.op == GraphOp::sort_values
                    ? sort(values[input]->view(), *node.parameters.axis,
                        node.parameters.sort_descending ? SortOrder::descending : SortOrder::ascending)
                    : top_k(values[input]->view(), *node.parameters.axis, *node.parameters.top_k_count,
                        node.parameters.top_k_smallest ? TopKMode::smallest : TopKMode::largest);
                if (!sorted) return std::unexpected(sorted.error());
                const auto& shape = nodes[input].shape;
                auto contribution = Tensor::allocate(DType::f32, shape);
                if (!contribution) return std::unexpected(contribution.error());
                for (std::size_t k=0; k<sorted->indices.values.size(); ++k) {
                    if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
                    auto source = index_from_linear(sorted->indices.shape,k);
                    auto dest = source;
                    dest[*node.parameters.axis] = static_cast<std::size_t>(sorted->indices.values[k]);
                    auto g = read_f32(gradients[i]->view(),source);
                    if (!g) return std::unexpected(g.error());
                    auto status = write_f32(contribution->view(),dest,*g);
                    if (!status) return std::unexpected(status.error());
                }
                auto status = accumulate(input,std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::l2_distance || node.op == GraphOp::l1_distance) {
                const auto left = node.inputs[0], right = node.inputs[1];
                auto contribution = distance_backward(values[left]->view(),values[right]->view(),
                    gradients[i]->view(),node.parameters,node.op == GraphOp::l1_distance,stop);
                if (!contribution) return std::unexpected(contribution.error());
                auto status = accumulate(left,std::move(contribution->first));
                if (!status) return std::unexpected(status.error());
                status = accumulate(right,std::move(contribution->second));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::dot) {
                const auto left = node.inputs[0], right = node.inputs[1];
                auto contribution = dot_backward(values[left]->view(), values[right]->view(),
                    gradients[i]->view(), node.parameters, stop);
                if (!contribution) return std::unexpected(contribution.error());
                auto status = accumulate(left, std::move(contribution->first));
                if (!status) return std::unexpected(status.error());
                status = accumulate(right, std::move(contribution->second));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::cosine_similarity) {
                const auto left = node.inputs[0], right = node.inputs[1];
                auto contribution = cosine_similarity_backward(values[left]->view(), values[right]->view(),
                    gradients[i]->view(), static_cast<std::ptrdiff_t>(*node.parameters.axis), node.parameters.keep_dims);
                if (!contribution) return std::unexpected(contribution.error());
                auto status = accumulate(left, std::move(contribution->first));
                if (!status) return std::unexpected(status.error());
                status = accumulate(right, std::move(contribution->second));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::l2_norm) {
                const auto input = node.inputs[0];
                auto contribution = l2_norm_backward(values[input]->view(), gradients[i]->view(),
                    static_cast<std::ptrdiff_t>(*node.parameters.axis), node.parameters.keep_dims, 0.0, stop);
                if (!contribution) return std::unexpected(contribution.error());
                auto status = accumulate(input, std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::reduce_max || node.op == GraphOp::reduce_min) {
                const auto input = node.inputs[0];
                auto contribution = extremum_reduction_backward(values[input]->view(), values[i]->view(),
                    gradients[i]->view(), node.parameters, stop);
                if (!contribution) return std::unexpected(contribution.error());
                auto status = accumulate(input, std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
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
            if (node.op == GraphOp::average_adaptive_pool2d || node.op == GraphOp::max_adaptive_pool2d) {
                const auto input = node.inputs[0];
                auto contribution = node.op == GraphOp::average_adaptive_pool2d
                    ? average_adaptive_pool2d_backward(values[input]->view(), gradients[i]->view(),
                        node.parameters.adaptive_output_height, node.parameters.adaptive_output_width, stop)
                    : max_adaptive_pool2d_backward(values[input]->view(), gradients[i]->view(),
                        node.parameters.adaptive_output_height, node.parameters.adaptive_output_width, stop);
                if (!contribution) return std::unexpected(contribution.error());
                auto status = accumulate(input, std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::rope) {
                const auto input = node.inputs[0];
                auto contribution = rope_backward(gradients[i]->view(), node.parameters.rotary_dimension,
                    node.parameters.rotary_position_offset, node.parameters.rotary_theta);
                if (!contribution) return std::unexpected(contribution.error());
                auto status = accumulate(input, std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::pixel_shuffle || node.op == GraphOp::pixel_unshuffle) {
                const auto input = node.inputs[0];
                auto contribution = node.op == GraphOp::pixel_shuffle
                    ? pixel_unshuffle(gradients[i]->view(), node.parameters.pixel_scale, default_max_bytes, stop)
                    : pixel_shuffle(gradients[i]->view(), node.parameters.pixel_scale, default_max_bytes, stop);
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
            if (node.op == GraphOp::layer_norm_affine || node.op == GraphOp::rms_norm_affine) {
                const auto input = node.inputs[0], scale_id = node.inputs[1];
                const auto source = values[input]->view(), gamma = values[scale_id]->view();
                const auto axis = *node.parameters.axis, width = source.shape()[axis];
                const bool centered = node.op == GraphOp::layer_norm_affine;
                auto normalized = centered ? layer_norm(source, axis, node.parameters.epsilon)
                                           : rms_norm(source, axis, node.parameters.epsilon);
                if(!normalized)return std::unexpected(normalized.error());
                auto weighted = Tensor::allocate(DType::f32, source.shape());
                if(!weighted)return std::unexpected(weighted.error());
                auto count = elements(source.shape());if(!count)return std::unexpected(count.error());
                std::vector<double> ds(width,0), db(centered?width:0,0);
                for(std::size_t k=0;k<*count;++k) {
                    if(stop.stop_requested())return detail::fail(ErrorCode::cancelled,"Differentiation cancelled");
                    auto index=index_from_linear(source.shape(),k);const auto c=index[axis];
                    auto g=read_f32(gradients[i]->view(),index);if(!g)return std::unexpected(g.error());
                    auto n=read_f32(normalized->view(),index);if(!n)return std::unexpected(n.error());
                    auto w=read_f32(gamma,Shape{c});if(!w)return std::unexpected(w.error());
                    auto status=write_f32(weighted->view(),index,*g * *w);if(!status)return std::unexpected(status.error());
                    ds[c]+=static_cast<double>(*g) * *n;
                    if(centered)db[c]+=*g;
                }
                auto dx=normalization_backward(source,normalized->view(),weighted->view(),axis,node.parameters.epsilon,centered,stop);
                if(!dx)return std::unexpected(dx.error());
                auto dscale=Tensor::allocate(DType::f32,{width});if(!dscale)return std::unexpected(dscale.error());
                for(std::size_t c=0;c<width;++c) {
                    if(stop.stop_requested())return detail::fail(ErrorCode::cancelled,"Differentiation cancelled");
                    auto status=detail::linear(dscale->view(),c,static_cast<float>(ds[c]));if(!status)return std::unexpected(status.error());
                }
                auto status=accumulate(input,std::move(*dx));if(!status)return std::unexpected(status.error());
                status=accumulate(scale_id,std::move(*dscale));if(!status)return std::unexpected(status.error());
                if(centered) {
                    auto dbias=Tensor::allocate(DType::f32,{width});if(!dbias)return std::unexpected(dbias.error());
                    for(std::size_t c=0;c<width;++c) {
                        auto written=detail::linear(dbias->view(),c,static_cast<float>(db[c]));if(!written)return std::unexpected(written.error());
                    }
                    status=accumulate(node.inputs[2],std::move(*dbias));if(!status)return std::unexpected(status.error());
                }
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
            if (node.op == GraphOp::lstm_hidden || node.op == GraphOp::lstm_cell_state) {
                const auto arg=[&](std::size_t k){return values[node.inputs[k]]->view();};
                LstmWeights weights{arg(3),arg(4),{},{}};
                if(node.inputs.size()==7) {
                    weights.input_bias=arg(5);weights.recurrent_bias=arg(6);
                } else if(node.inputs.size()==6) {
                    if(node.parameters.lstm_recurrent_bias_only) weights.recurrent_bias=arg(5);
                    else weights.input_bias=arg(5);
                }
                auto result=lstm_cell_backward(arg(0),arg(1),arg(2),weights,gradients[i]->view(),
                    node.op==GraphOp::lstm_hidden ? LstmOutput::hidden : LstmOutput::cell,stop);
                if(!result)return std::unexpected(result.error());
                auto status=accumulate(node.inputs[0],std::move(result->input));if(!status)return std::unexpected(status.error());
                status=accumulate(node.inputs[1],std::move(result->previous_hidden));if(!status)return std::unexpected(status.error());
                status=accumulate(node.inputs[2],std::move(result->previous_cell));if(!status)return std::unexpected(status.error());
                status=accumulate(node.inputs[3],std::move(result->input_weights));if(!status)return std::unexpected(status.error());
                status=accumulate(node.inputs[4],std::move(result->recurrent_weights));if(!status)return std::unexpected(status.error());
                if(weights.input_bias) {
                    if(!result->input_bias)return detail::fail(ErrorCode::graph,"LSTM input bias gradient absent");
                    status=accumulate(node.inputs[5],std::move(*result->input_bias));if(!status)return std::unexpected(status.error());
                }
                if(weights.recurrent_bias) {
                    if(!result->recurrent_bias)return detail::fail(ErrorCode::graph,"LSTM recurrent bias gradient absent");
                    status=accumulate(node.inputs[node.inputs.size()==7?6:5],std::move(*result->recurrent_bias));if(!status)return std::unexpected(status.error());
                }
                continue;
            }
            if (node.op == GraphOp::gru_cell) {
                const auto arg = [&](std::size_t k) { return values[node.inputs[k]]->view(); };
                GruWeights weights{arg(2), arg(3), {}, {}};
                if (node.inputs.size() == 6) {
                    weights.input_bias = arg(4);
                    weights.recurrent_bias = arg(5);
                } else if (node.inputs.size() == 5) {
                    if (node.parameters.gru_recurrent_bias_only) weights.recurrent_bias = arg(4);
                    else weights.input_bias = arg(4);
                }
                auto result = gru_cell_backward(arg(0), arg(1), weights, gradients[i]->view());
                if (!result) return std::unexpected(result.error());
                auto status = accumulate(node.inputs[0], std::move(result->input));
                if (!status) return std::unexpected(status.error());
                status = accumulate(node.inputs[1], std::move(result->previous_hidden));
                if (!status) return std::unexpected(status.error());
                status = accumulate(node.inputs[2], std::move(result->input_weights));
                if (!status) return std::unexpected(status.error());
                status = accumulate(node.inputs[3], std::move(result->recurrent_weights));
                if (!status) return std::unexpected(status.error());
                if (weights.input_bias) {
                    if (!result->input_bias) return detail::fail(ErrorCode::graph, "GRU input bias gradient absent");
                    status = accumulate(node.inputs[4], std::move(*result->input_bias));
                    if (!status) return std::unexpected(status.error());
                }
                if (weights.recurrent_bias) {
                    if (!result->recurrent_bias) return detail::fail(ErrorCode::graph, "GRU recurrent bias gradient absent");
                    status = accumulate(node.inputs[node.inputs.size() == 6 ? 5 : 4], std::move(*result->recurrent_bias));
                    if (!status) return std::unexpected(status.error());
                }
                continue;
            }
            if (node.op == GraphOp::clamp) {
                const auto input = node.inputs[0];
                const float minimum = *node.parameters.clamp_min, maximum = *node.parameters.clamp_max;
                auto contribution = Tensor::allocate(DType::f32, nodes[input].shape);
                if (!contribution) return std::unexpected(contribution.error());
                auto count = elements(nodes[input].shape);
                if (!count) return std::unexpected(count.error());
                const auto source = values[input]->view();
                const auto seed = gradients[i]->view();
                for (std::size_t k = 0; k < *count; ++k) {
                    if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
                    auto x = detail::linear(source, k);
                    if (!x) return std::unexpected(x.error());
                    auto g = detail::linear(seed, k);
                    if (!g) return std::unexpected(g.error());
                    const float derivative = std::isnan(*x) ? std::numeric_limits<float>::quiet_NaN()
                        : minimum < maximum && *x >= minimum && *x <= maximum ? *g : 0.0f;
                    auto written = detail::linear(contribution->view(), k, derivative);
                    if (!written) return std::unexpected(written.error());
                }
                auto status = accumulate(input, std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::abs) {
                const auto input = node.inputs[0];
                auto contribution = Tensor::allocate(DType::f32, nodes[input].shape);
                if (!contribution) return std::unexpected(contribution.error());
                auto count = elements(nodes[input].shape);
                if (!count) return std::unexpected(count.error());
                const auto source = values[input]->view();
                const auto seed = gradients[i]->view();
                for (std::size_t k = 0; k < *count; ++k) {
                    if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
                    auto x = detail::linear(source, k);
                    if (!x) return std::unexpected(x.error());
                    auto g = detail::linear(seed, k);
                    if (!g) return std::unexpected(g.error());
                    const float gradient = std::isnan(*x) ? std::numeric_limits<float>::quiet_NaN()
                        : *x == 0.0f ? 0.0f : std::signbit(*x) ? -*g : *g;
                    auto written = detail::linear(contribution->view(), k, gradient);
                    if (!written) return std::unexpected(written.error());
                }
                auto status = accumulate(input, std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::neg) {
                if (node.inputs.size() != 1)
                    return detail::fail(ErrorCode::graph, "Invalid negation node");
                auto contribution = unary(UnaryOp::neg, gradients[i]->view());
                if (!contribution) return std::unexpected(contribution.error());
                auto status = accumulate(node.inputs[0], std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::log || node.op == GraphOp::log1p) {
                if (node.inputs.size() != 1)
                    return detail::fail(ErrorCode::graph, "Invalid logarithm node");
                const auto input = node.inputs[0];
                auto contribution = logarithm_backward(values[input]->view(), gradients[i]->view(), stop, node.op == GraphOp::log1p);
                if (!contribution) return std::unexpected(contribution.error());
                auto status = accumulate(input, std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::sqrt) {
                if (node.inputs.size() != 1)
                    return detail::fail(ErrorCode::graph, "Invalid square root node");
                const auto input = node.inputs[0];
                auto denominator = scale(values[i]->view(), 2.0f);
                if (!denominator) return std::unexpected(denominator.error());
                auto contribution = binary(BinaryOp::div, gradients[i]->view(), denominator->view());
                if (!contribution) return std::unexpected(contribution.error());
                auto status = accumulate(input, std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::expm1) {
                const auto input = node.inputs[0];
                auto contribution = Tensor::allocate(DType::f32, nodes[input].shape);
                if (!contribution) return std::unexpected(contribution.error());
                auto count = elements(nodes[input].shape);
                if (!count) return std::unexpected(count.error());
                const auto source = values[input]->view();
                const auto seed = gradients[i]->view();
                for (std::size_t k = 0; k < *count; ++k) {
                    if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Differentiation cancelled");
                    auto x = detail::linear(source, k);
                    if (!x) return std::unexpected(x.error());
                    auto g = detail::linear(seed, k);
                    if (!g) return std::unexpected(g.error());
                    // expm1(x)+1 can round away small derivatives; compute
                    // exp(x) before narrowing, including the seed product.
                    // Finite x and zero seed have exact zero derivative even
                    // when exp(x) itself overflows double.
                    const float gradient = std::isfinite(*x) && *g == 0.0f ? *g
                        : static_cast<float>(std::exp(static_cast<double>(*x)) * static_cast<double>(*g));
                    auto written = detail::linear(contribution->view(), k, gradient);
                    if (!written) return std::unexpected(written.error());
                }
                auto status = accumulate(input, std::move(*contribution));
                if (!status) return std::unexpected(status.error());
                continue;
            }
            if (node.op == GraphOp::exp) {
                if (node.inputs.size() != 1)
                    return detail::fail(ErrorCode::graph, "Invalid exponential node");
                const auto input = node.inputs[0];
                auto contribution = binary(BinaryOp::mul, gradients[i]->view(), values[i]->view());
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
            case GraphOp::minimum:
            case GraphOp::maximum: {
                auto parts = extremum_backward(av, bv, g, node.op == GraphOp::maximum, stop);
                if (!parts) return std::unexpected(parts.error());
                ga = std::move(parts->first);
                gb = std::move(parts->second);
                break;
            }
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

Result<std::vector<Tensor>> differentiate(const Graph& graph, std::span<const InputBinding> inputs,
    NodeId loss, std::span<const NodeId> wrt, std::stop_token stop) {
    return differentiate_impl(graph, inputs, loss, nullptr, wrt, stop);
}

Result<std::vector<Tensor>> differentiate_seeded(const Graph& graph,
    std::span<const InputBinding> inputs, NodeId output, TensorView seed,
    std::span<const NodeId> wrt, std::stop_token stop) {
    return differentiate_impl(graph, inputs, output, &seed, wrt, stop);
}
}
