// SPDX-License-Identifier: Apache-2.0
#include "gated_transformer_block.hpp"
#include "cpu_detail.hpp"
#include "matmul.hpp"
#include "multihead_attention.hpp"
#include "nn.hpp"
#include "ops.hpp"
#include <cmath>
#include <limits>
#include <utility>

namespace cx::tensor {
namespace {

Result<std::size_t> multiply_size(std::size_t a, std::size_t b) {
    if (b && a > std::numeric_limits<std::size_t>::max() / b)
        return detail::fail(ErrorCode::overflow, "Gated block dimension overflow");
    return a * b;
}

Result<std::size_t> tensor_bytes(const Shape& shape) {
    auto count = elements(shape);
    if (!count) return std::unexpected(count.error());
    return multiply_size(*count, sizeof(float));
}

Result<void> require_shape(TensorView view, const Shape& shape) {
    auto valid = detail::f32_view(view);
    if (!valid) return valid;
    if (view.shape() != shape)
        return detail::fail(ErrorCode::incompatible_shape, "Gated block weight shape mismatch");
    return {};
}

Result<void> check_cancelled(std::stop_token token) {
    if (token.stop_requested())
        return detail::fail(ErrorCode::cancelled, "Gated block cancelled");
    return {};
}

Result<TensorView> reshape_heads(TensorView view, std::size_t batch,
                                 std::size_t tokens, std::size_t heads,
                                 std::size_t depth) {
    auto layout = reshape(view.layout, {batch, tokens, heads, depth});
    if (!layout) return std::unexpected(layout.error());
    const std::size_t order[] = {0, 2, 1, 3};
    auto transposed = transpose(*layout, order);
    if (!transposed) return std::unexpected(transposed.error());
    return TensorView{std::move(*transposed), view.storage};
}

struct Workspace {
    std::size_t remaining;
    Result<void> reserve(const Shape& shape) {
        auto bytes = tensor_bytes(shape);
        if (!bytes) return std::unexpected(bytes.error());
        if (*bytes > remaining)
            return detail::fail(ErrorCode::allocation, "Gated block workspace budget exceeded");
        remaining -= *bytes;
        return {};
    }
};

} // namespace

Result<Tensor> gated_transformer_block(TensorView input,
    const GatedTransformerWeights& weights, const GatedTransformerOptions& options) {
    return detail::guard([&]() -> Result<Tensor> {
        auto stop = check_cancelled(options.stop_token);
        if (!stop) return std::unexpected(stop.error());
        auto valid = detail::f32_view(input);
        if (!valid) return std::unexpected(valid.error());
        const auto& shape = input.shape();
        if (shape.size() != 3 || !shape[0] || !shape[1] || !shape[2])
            return detail::fail(ErrorCode::invalid_shape, "Expected positive [batch, tokens, hidden]");
        const auto batch = shape[0], tokens = shape[1], hidden = shape[2];
        if (!options.query_heads || !options.kv_heads || !options.depth ||
            options.query_heads % options.kv_heads)
            return detail::fail(ErrorCode::invalid_shape, "Invalid grouped attention heads or depth");
        if (!(options.epsilon > 0) || !std::isfinite(options.epsilon))
            return detail::fail(ErrorCode::invalid_data, "RMS epsilon must be finite and positive");
        switch (options.operation) {
            case GatedFeedForwardOp::swiglu: case GatedFeedForwardOp::geglu: break;
            default: return detail::fail(ErrorCode::unsupported, "Unsupported gated activation");
        }
        auto qw = multiply_size(options.query_heads, options.depth);
        auto kw = multiply_size(options.kv_heads, options.depth);
        if (!qw) return std::unexpected(qw.error());
        if (!kw) return std::unexpected(kw.error());
        auto gate_valid = detail::f32_view(weights.feed_forward.gate);
        if (!gate_valid) return std::unexpected(gate_valid.error());
        const auto& gate_shape = weights.feed_forward.gate.shape();
        if (gate_shape.size() != 2 || !gate_shape[1])
            return detail::fail(ErrorCode::invalid_shape, "Expected positive gated intermediate width");
        const auto intermediate = gate_shape[1];
        const auto& att = weights.attention;
        const auto& ff = weights.feed_forward;
        for (auto result : {require_shape(weights.attention_norm, {hidden}),
                            require_shape(weights.feed_forward_norm, {hidden}),
                            require_shape(att.query, {hidden, *qw}),
                            require_shape(att.key, {hidden, *kw}),
                            require_shape(att.value, {hidden, *kw}),
                            require_shape(att.output, {*qw, hidden}),
                            require_shape(ff.gate, {hidden, intermediate}),
                            require_shape(ff.up, {hidden, intermediate}),
                            require_shape(ff.down, {intermediate, hidden})})
            if (!result) return std::unexpected(result.error());
        if (options.additive_mask) {
            auto mask_valid = detail::f32_view(*options.additive_mask);
            if (!mask_valid) return std::unexpected(mask_valid.error());
            auto broadcast = broadcast_shape(options.additive_mask->shape(),
                                              {batch, options.query_heads, tokens, tokens});
            if (!broadcast) return std::unexpected(broadcast.error());
            if (*broadcast != Shape{batch, options.query_heads, tokens, tokens})
                return detail::fail(ErrorCode::incompatible_shape, "Invalid attention mask shape");
        }
        auto out_bytes = tensor_bytes(shape);
        if (!out_bytes) return std::unexpected(out_bytes.error());
        if (*out_bytes > options.max_output_bytes)
            return detail::fail(ErrorCode::allocation, "Gated block output budget exceeded");
        const Shape qs{batch, tokens, *qw}, ks{batch, tokens, *kw};
        auto qbytes = tensor_bytes(qs);
        auto kbytes = tensor_bytes(ks);
        if (!qbytes) return std::unexpected(qbytes.error());
        if (!kbytes) return std::unexpected(kbytes.error());

        // Count cumulative payloads, including the final residual and the
        // gated operator's output and workspace. Attention receives the rest.
        Workspace workspace{options.max_workspace_bytes};
        for (const auto& s : {shape, shape, qs, ks, ks, qs, qs, shape,
                              shape, shape, shape, shape}) {
            auto reserved = workspace.reserve(s);
            if (!reserved) return std::unexpected(reserved.error());
        }
        const Shape fs{batch, tokens, intermediate};
        Workspace ff_workspace{workspace.remaining};
        for (const auto& s : {fs, fs, fs, fs, shape}) {
            auto reserved = ff_workspace.reserve(s);
            if (!reserved) return std::unexpected(reserved.error());
        }
        auto ff_bytes = tensor_bytes(fs);
        if (!ff_bytes) return std::unexpected(ff_bytes.error());
        const auto ff_scratch = workspace.remaining - ff_workspace.remaining;
        workspace.remaining = ff_workspace.remaining;
        if (*qbytes > workspace.remaining)
            return detail::fail(ErrorCode::allocation, "Gated block attention budget exceeded");

        auto norm = rms_norm(input, 2, options.epsilon);
        if (!norm) return std::unexpected(norm.error());
        auto scaled = binary(BinaryOp::mul, norm->view(), weights.attention_norm);
        if (!scaled) return std::unexpected(scaled.error());
        stop = check_cancelled(options.stop_token);
        if (!stop) return std::unexpected(stop.error());
        auto q = matmul(scaled->view(), att.query, *qbytes);
        if (!q) return std::unexpected(q.error());
        stop = check_cancelled(options.stop_token);
        if (!stop) return std::unexpected(stop.error());
        auto k = matmul(scaled->view(), att.key, *kbytes);
        if (!k) return std::unexpected(k.error());
        stop = check_cancelled(options.stop_token);
        if (!stop) return std::unexpected(stop.error());
        auto v = matmul(scaled->view(), att.value, *kbytes);
        if (!v) return std::unexpected(v.error());
        auto qh = reshape_heads(q->view(), batch, tokens, options.query_heads, options.depth);
        auto kh = reshape_heads(k->view(), batch, tokens, options.kv_heads, options.depth);
        auto vh = reshape_heads(v->view(), batch, tokens, options.kv_heads, options.depth);
        if (!qh) return std::unexpected(qh.error());
        if (!kh) return std::unexpected(kh.error());
        if (!vh) return std::unexpected(vh.error());
        MultiheadAttentionOptions attention_options;
        attention_options.causal = options.causal;
        attention_options.additive_mask = options.additive_mask;
        attention_options.max_bytes = workspace.remaining;
        attention_options.stop_token = options.stop_token;
        auto attention = multihead_attention(*qh, *kh, *vh, attention_options);
        if (!attention) return std::unexpected(attention.error());
        stop = check_cancelled(options.stop_token);
        if (!stop) return std::unexpected(stop.error());
        const std::size_t order[] = {0, 2, 1, 3};
        auto reordered = transpose(attention->view().layout, order);
        if (!reordered) return std::unexpected(reordered.error());
        auto packed = pack(TensorView{std::move(*reordered), attention->view().storage}, *qbytes);
        if (!packed) return std::unexpected(packed.error());
        auto merged_layout = reshape(packed->view().layout, qs);
        if (!merged_layout) return std::unexpected(merged_layout.error());
        auto projected = matmul(TensorView{std::move(*merged_layout), packed->view().storage},
                                att.output, *out_bytes);
        if (!projected) return std::unexpected(projected.error());
        stop = check_cancelled(options.stop_token);
        if (!stop) return std::unexpected(stop.error());
        auto residual = binary(BinaryOp::add, input, projected->view());
        if (!residual) return std::unexpected(residual.error());
        auto norm2 = rms_norm(residual->view(), 2, options.epsilon);
        if (!norm2) return std::unexpected(norm2.error());
        auto scaled2 = binary(BinaryOp::mul, norm2->view(), weights.feed_forward_norm);
        if (!scaled2) return std::unexpected(scaled2.error());
        stop = check_cancelled(options.stop_token);
        if (!stop) return std::unexpected(stop.error());
        GatedFeedForwardOptions ff_options;
        ff_options.operation = options.operation;
        ff_options.max_workspace_bytes = ff_scratch - *out_bytes;
        ff_options.max_output_bytes = *out_bytes;
        ff_options.stop_token = options.stop_token;
        auto update = gated_feed_forward(scaled2->view(), ff, ff_options);
        if (!update) return std::unexpected(update.error());
        stop = check_cancelled(options.stop_token);
        if (!stop) return std::unexpected(stop.error());
        auto result = binary(BinaryOp::add, residual->view(), update->view());
        if (!result) return std::unexpected(result.error());
        stop = check_cancelled(options.stop_token);
        if (!stop) return std::unexpected(stop.error());
        return result;
    });
}

} // namespace cx::tensor
