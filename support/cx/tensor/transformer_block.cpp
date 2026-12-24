// SPDX-License-Identifier: Apache-2.0
#include "transformer_block.hpp"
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

Result<std::size_t> checked_product(std::size_t a, std::size_t b) {
    if (b && a > std::numeric_limits<std::size_t>::max() / b)
        return detail::fail(ErrorCode::overflow, "Transformer dimension overflow");
    return a * b;
}

Result<std::size_t> payload_bytes(const Shape& shape) {
    auto count = elements(shape);
    if (!count) return std::unexpected(count.error());
    return checked_product(*count, sizeof(float));
}

Result<void> check_matrix(TensorView matrix, std::size_t rows, std::size_t cols) {
    auto valid = detail::f32_view(matrix);
    if (!valid) return valid;
    if (matrix.shape() != Shape{rows, cols})
        return detail::fail(ErrorCode::incompatible_shape, "Transformer weight shape mismatch");
    return {};
}

Result<TensorView> reshape_view(TensorView view, Shape shape) {
    auto layout = reshape(view.layout, std::move(shape));
    if (!layout) return std::unexpected(layout.error());
    return TensorView{std::move(*layout), view.storage};
}

Result<TensorView> permute_heads(TensorView view) {
    const std::size_t order[] = {0, 2, 1, 3};
    auto layout = transpose(view.layout, order);
    if (!layout) return std::unexpected(layout.error());
    return TensorView{std::move(*layout), view.storage};
}

Result<void> check_stop(std::stop_token token) {
    if (token.stop_requested())
        return detail::fail(ErrorCode::cancelled, "Transformer block cancelled");
    return {};
}

// Reserve the sum of the payloads of all explicitly created intermediates.
// Counting even tensors whose lifetimes do not overlap makes the bound
// conservative and independent of allocation reuse.
struct Workspace {
    std::size_t remaining;
    Result<void> reserve(const Shape& shape) {
        auto bytes = payload_bytes(shape);
        if (!bytes) return std::unexpected(bytes.error());
        if (*bytes > remaining)
            return detail::fail(ErrorCode::allocation, "Transformer workspace budget exceeded");
        remaining -= *bytes;
        return {};
    }
};

Result<TensorView> split_heads(TensorView projected, std::size_t batch,
                               std::size_t tokens, std::size_t heads,
                               std::size_t depth) {
    auto split = reshape_view(projected, {batch, tokens, heads, depth});
    if (!split) return std::unexpected(split.error());
    return permute_heads(*split);
}

} // namespace

Result<Tensor> transformer_block(TensorView input,
                                 const TransformerAttentionWeights& weights,
                                 const TransformerBlockOptions& options) {
    return detail::guard([&]() -> Result<Tensor> {
        auto stop = check_stop(options.stop_token);
        if (!stop) return std::unexpected(stop.error());
        auto valid = detail::f32_view(input);
        if (!valid) return std::unexpected(valid.error());
        if (input.shape().size() != 3 || !input.shape()[0] ||
            !input.shape()[1] || !input.shape()[2])
            return detail::fail(ErrorCode::invalid_shape, "Expected positive [batch, tokens, hidden]");
        const auto batch = input.shape()[0];
        const auto tokens = input.shape()[1];
        const auto hidden = input.shape()[2];
        const auto qh = options.query_heads;
        const auto kh = options.kv_heads;
        const auto depth = options.depth;
        if (!qh || !kh || !depth || qh % kh)
            return detail::fail(ErrorCode::invalid_shape, "Invalid grouped attention heads or depth");
        if (!(options.epsilon > 0) || !std::isfinite(options.epsilon))
            return detail::fail(ErrorCode::invalid_data, "RMS epsilon must be finite and positive");
        auto qw = checked_product(qh, depth);
        auto kw = checked_product(kh, depth);
        if (!qw) return std::unexpected(qw.error());
        if (!kw) return std::unexpected(kw.error());
        for (auto result : {check_matrix(weights.query, hidden, *qw),
                            check_matrix(weights.key, hidden, *kw),
                            check_matrix(weights.value, hidden, *kw),
                            check_matrix(weights.output, *qw, hidden)})
            if (!result) return std::unexpected(result.error());

        if (options.additive_mask) {
            auto mask_valid = detail::f32_view(*options.additive_mask);
            if (!mask_valid) return std::unexpected(mask_valid.error());
            auto broadcast = broadcast_shape(options.additive_mask->shape(),
                                              {batch, qh, tokens, tokens});
            if (!broadcast) return std::unexpected(broadcast.error());
            if (*broadcast != Shape{batch, qh, tokens, tokens})
                return detail::fail(ErrorCode::incompatible_shape, "Invalid attention mask shape");
        }
        std::size_t intermediate = 0;
        if (options.feed_forward) {
            const auto& ff = *options.feed_forward;
            auto up_valid = detail::f32_view(ff.up);
            if (!up_valid) return std::unexpected(up_valid.error());
            if (ff.up.shape().size() != 2 || !ff.up.shape()[1])
                return detail::fail(ErrorCode::invalid_shape, "Expected positive feed-forward width");
            intermediate = ff.up.shape()[1];
            auto up = check_matrix(ff.up, hidden, intermediate);
            if (!up) return std::unexpected(up.error());
            auto down = check_matrix(ff.down, intermediate, hidden);
            if (!down) return std::unexpected(down.error());
            switch (ff.activation) {
                case ActivationOp::sigmoid: case ActivationOp::silu:
                case ActivationOp::gelu: case ActivationOp::tanh: break;
                default: return detail::fail(ErrorCode::unsupported, "Unsupported feed-forward activation");
            }
        }
        auto out_bytes = payload_bytes(input.shape());
        if (!out_bytes) return std::unexpected(out_bytes.error());
        if (*out_bytes > options.max_output_bytes)
            return detail::fail(ErrorCode::allocation, "Transformer output budget exceeded");

        Workspace workspace{options.max_workspace_bytes};
        const Shape base{batch, tokens, hidden};
        const Shape qshape{batch, tokens, *qw};
        const Shape kvshape{batch, tokens, *kw};
        // Norm, Q/K/V, packed attention, output projection, and residual.
        // The final residual is the returned output when there is no FFN.
        for (const auto& shape : {base, qshape, kvshape, kvshape, qshape, base}) {
            auto reserved = workspace.reserve(shape);
            if (!reserved) return std::unexpected(reserved.error());
        }
        if (options.feed_forward) {
            for (const auto& shape : {base, base, Shape{batch, tokens, intermediate},
                                      Shape{batch, tokens, intermediate}, base}) {
                auto reserved = workspace.reserve(shape);
                if (!reserved) return std::unexpected(reserved.error());
            }
        }
        // Attention's output is separate from its packed copy. Its remaining
        // allowance is passed directly to the attention operator.
        auto attention_bytes = payload_bytes(qshape);
        if (!attention_bytes) return std::unexpected(attention_bytes.error());
        if (*attention_bytes > workspace.remaining)
            return detail::fail(ErrorCode::allocation, "Transformer attention budget exceeded");

        auto norm = rms_norm(input, 2, options.epsilon);
        if (!norm) return std::unexpected(norm.error());
        stop = check_stop(options.stop_token);
        if (!stop) return std::unexpected(stop.error());
        auto q = matmul(norm->view(), weights.query, *attention_bytes);
        if (!q) return std::unexpected(q.error());
        stop = check_stop(options.stop_token);
        if (!stop) return std::unexpected(stop.error());
        auto kbytes = payload_bytes(kvshape);
        if (!kbytes) return std::unexpected(kbytes.error());
        auto k = matmul(norm->view(), weights.key, *kbytes);
        if (!k) return std::unexpected(k.error());
        stop = check_stop(options.stop_token);
        if (!stop) return std::unexpected(stop.error());
        auto v = matmul(norm->view(), weights.value, *kbytes);
        if (!v) return std::unexpected(v.error());
        auto qheads = split_heads(q->view(), batch, tokens, qh, depth);
        auto kheads = split_heads(k->view(), batch, tokens, kh, depth);
        auto vheads = split_heads(v->view(), batch, tokens, kh, depth);
        if (!qheads) return std::unexpected(qheads.error());
        if (!kheads) return std::unexpected(kheads.error());
        if (!vheads) return std::unexpected(vheads.error());
        MultiheadAttentionOptions attention_options;
        attention_options.causal = options.causal;
        attention_options.additive_mask = options.additive_mask;
        attention_options.max_bytes = workspace.remaining;
        attention_options.stop_token = options.stop_token;
        auto attention = multihead_attention(*qheads, *kheads, *vheads, attention_options);
        if (!attention) return std::unexpected(attention.error());
        stop = check_stop(options.stop_token);
        if (!stop) return std::unexpected(stop.error());
        auto reordered = permute_heads(attention->view());
        if (!reordered) return std::unexpected(reordered.error());
        auto packed = pack(*reordered, *attention_bytes);
        if (!packed) return std::unexpected(packed.error());
        auto merged = reshape_view(packed->view(), qshape);
        if (!merged) return std::unexpected(merged.error());
        auto projected = matmul(*merged, weights.output, *out_bytes);
        if (!projected) return std::unexpected(projected.error());
        stop = check_stop(options.stop_token);
        if (!stop) return std::unexpected(stop.error());
        auto residual = binary(BinaryOp::add, input, projected->view());
        if (!residual) return std::unexpected(residual.error());
        stop = check_stop(options.stop_token);
        if (!stop) return std::unexpected(stop.error());
        if (!options.feed_forward) return residual;

        const auto& ff = *options.feed_forward;
        auto norm2 = rms_norm(residual->view(), 2, options.epsilon);
        if (!norm2) return std::unexpected(norm2.error());
        stop = check_stop(options.stop_token);
        if (!stop) return std::unexpected(stop.error());
        auto ffbytes = payload_bytes({batch, tokens, intermediate});
        if (!ffbytes) return std::unexpected(ffbytes.error());
        auto up = matmul(norm2->view(), ff.up, *ffbytes);
        if (!up) return std::unexpected(up.error());
        stop = check_stop(options.stop_token);
        if (!stop) return std::unexpected(stop.error());
        auto activated = activate(up->view(), ff.activation, *ffbytes);
        if (!activated) return std::unexpected(activated.error());
        stop = check_stop(options.stop_token);
        if (!stop) return std::unexpected(stop.error());
        auto down = matmul(activated->view(), ff.down, *out_bytes);
        if (!down) return std::unexpected(down.error());
        stop = check_stop(options.stop_token);
        if (!stop) return std::unexpected(stop.error());
        auto result = binary(BinaryOp::add, residual->view(), down->view());
        if (!result) return std::unexpected(result.error());
        stop = check_stop(options.stop_token);
        if (!stop) return std::unexpected(stop.error());
        return result;
    });
}

} // namespace cx::tensor
