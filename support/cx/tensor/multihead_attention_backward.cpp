// SPDX-License-Identifier: Apache-2.0
#include "multihead_attention_backward.hpp"
#include "cpu_detail.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace cx::tensor {
namespace {
using Index4 = std::array<std::size_t, 4>;
constexpr auto inf = std::numeric_limits<double>::infinity();

bool add_size(std::size_t a, std::size_t b, std::size_t& out) {
    if (b > std::numeric_limits<std::size_t>::max() - a) return false;
    out = a + b;
    return true;
}
bool mul_size(std::size_t a, std::size_t b, std::size_t& out) {
    if (a && b > std::numeric_limits<std::size_t>::max() / a) return false;
    out = a * b;
    return true;
}
Result<std::size_t> bytes_for(const Shape& shape) {
    auto n = elements(shape);
    if (!n) return std::unexpected(n.error());
    std::size_t bytes;
    if (!mul_size(*n, sizeof(float), bytes))
        return detail::fail(ErrorCode::overflow, "Attention gradient size overflows");
    return bytes;
}
}

Result<MultiheadAttentionBackwardResult> multihead_attention_backward(
    TensorView q, TensorView k, TensorView v, TensorView upstream,
    MultiheadAttentionBackwardOptions options) {
    return detail::guard([&]() -> Result<MultiheadAttentionBackwardResult> {
        for (auto input : {q, k, v, upstream}) {
            if (auto status = detail::f32_view(input); !status)
                return std::unexpected(status.error());
            if (input.layout.shape.size() != 4)
                return detail::fail(ErrorCode::invalid_shape, "Attention backward requires rank four tensors");
        }
        const auto& qs = q.layout.shape;
        const auto& ks = k.layout.shape;
        const auto& vs = v.layout.shape;
        const auto& gs = upstream.layout.shape;
        const auto batches = qs[0], heads = qs[1], queries = qs[2], depth = qs[3];
        const auto kv_heads = ks[1], keys = ks[2], value_depth = vs[3];
        if (!heads || !kv_heads || !depth || heads % kv_heads)
            return detail::fail(ErrorCode::invalid_shape, "Invalid attention heads or depth");
        if (ks[0] != batches || vs[0] != batches || vs[1] != kv_heads ||
            vs[2] != keys || ks[3] != depth || gs != Shape{batches, heads, queries, value_depth})
            return detail::fail(ErrorCode::incompatible_shape, "Incompatible attention backward dimensions");
        if (options.causal && queries && options.causal_offset >
            std::numeric_limits<std::size_t>::max() - (queries - 1))
            return detail::fail(ErrorCode::overflow, "Causal query position overflows");
        if (options.additive_mask) {
            if (auto status = detail::f32_view(*options.additive_mask); !status)
                return std::unexpected(status.error());
            const Shape score_shape{batches, heads, queries, keys};
            auto shape = broadcast_shape(score_shape, options.additive_mask->layout.shape);
            if (!shape || *shape != score_shape)
                return detail::fail(ErrorCode::incompatible_shape, "Attention mask cannot broadcast to scores");
        } else if (options.compute_mask_gradient) {
            return detail::fail(ErrorCode::invalid_shape, "Mask gradient requested without an additive mask");
        }
        if (options.stop_token.stop_requested())
            return detail::fail(ErrorCode::cancelled, "Attention backward cancelled");

        const Shape qshape = qs, kshape = ks, vshape = vs;
        auto qb = bytes_for(qshape), kb = bytes_for(kshape), vb = bytes_for(vshape);
        if (!qb) return std::unexpected(qb.error());
        if (!kb) return std::unexpected(kb.error());
        if (!vb) return std::unexpected(vb.error());
        std::size_t total = 0;
        for (auto n : {*qb, *kb, *vb})
            if (!add_size(total, n, total)) return detail::fail(ErrorCode::overflow, "Attention gradient size overflows");
        if (options.compute_mask_gradient) {
            auto mb = bytes_for(options.additive_mask->layout.shape);
            if (!mb) return std::unexpected(mb.error());
            if (!add_size(total, *mb, total)) return detail::fail(ErrorCode::overflow, "Mask gradient size overflows");
        }
        std::size_t workspace_elements, workspace_bytes, value_accumulation_bytes;
        if (!mul_size(keys, 4, workspace_elements) || !mul_size(workspace_elements, sizeof(double), workspace_bytes) ||
            !mul_size(*vb/sizeof(float),2*sizeof(double),value_accumulation_bytes) ||
            !add_size(total, value_accumulation_bytes, total) ||
            !add_size(total, workspace_bytes, total) || total > options.max_bytes)
            return detail::fail(ErrorCode::allocation, "Attention backward outputs and workspace exceed byte budget");

        auto dq = Tensor::allocate(DType::f32, qshape, options.max_bytes);
        auto dk = Tensor::allocate(DType::f32, kshape, options.max_bytes);
        auto dv = Tensor::allocate(DType::f32, vshape, options.max_bytes);
        if (!dq) return std::unexpected(dq.error());
        if (!dk) return std::unexpected(dk.error());
        if (!dv) return std::unexpected(dv.error());
        std::optional<Tensor> dm;
        if (options.compute_mask_gradient) {
            auto result = Tensor::allocate(DType::f32, options.additive_mask->layout.shape, options.max_bytes);
            if (!result) return std::unexpected(result.error());
            dm.emplace(std::move(*result));
        }

        // Validate every input before accumulating into private outputs. This also
        // makes NaN and positive infinity explicitly unsupported training data.
        auto finite = [&](TensorView input, bool mask) -> Result<void> {
            auto count = elements(input.layout.shape);
            if (!count) return std::unexpected(count.error());
            for (std::size_t i = 0; i < *count; ++i) {
                if(options.stop_token.stop_requested())return detail::fail(ErrorCode::cancelled,"Attention backward cancelled");
                auto x = detail::linear(input, i);
                if (!x) return std::unexpected(x.error());
                if (!std::isfinite(*x) && !(mask && *x == -std::numeric_limits<float>::infinity()))
                    return detail::fail(ErrorCode::unsupported, "Attention backward requires finite training values; only -infinity masks are supported");
            }
            return {};
        };
        for (auto input : {q, k, v, upstream}) {
            auto status = finite(input, false);
            if (!status) return std::unexpected(status.error());
        }
        if (options.additive_mask) {
            auto status = finite(*options.additive_mask, true);
            if (!status) return std::unexpected(status.error());
        }

        auto mq = dq->view(); auto mk = dk->view(); auto mv = dv->view();
        std::optional<MutableTensorView> mm;
        if (dm) mm = dm->view();
        std::vector<double> score(keys), probability(keys), dp(keys), ds(keys);
        // A shared KV head receives many query-head contributions. Narrow
        // dV only once, preserving finite cancellation residuals.
        std::vector<double> value_gradient(*vb/sizeof(float),0.0);
        std::vector<double> value_correction(value_gradient.size(),0.0);
        const double scale = 1.0 / std::sqrt(static_cast<double>(depth));
        for (std::size_t b = 0; b < batches; ++b)
            for (std::size_t h = 0; h < heads; ++h)
                for (std::size_t r = 0; r < queries; ++r) {
                    if (options.stop_token.stop_requested())
                        return detail::fail(ErrorCode::cancelled, "Attention backward cancelled");
                    const auto kh = h / (heads / kv_heads);
                    std::size_t allowed = 0;
                    double maximum = -inf;
                    for (std::size_t j = 0; j < keys; ++j) {
                        if (options.stop_token.stop_requested())
                            return detail::fail(ErrorCode::cancelled, "Attention backward cancelled");
                        score[j] = -inf; probability[j] = 0;
                        if (options.causal && j > options.causal_offset + r) continue;
                        double mask = 0;
                        if (options.additive_mask) {
                            auto mi = broadcast_index(Index4{b, h, r, j}, options.additive_mask->layout.shape);
                            auto x = read_f32(*options.additive_mask, mi);
                            if (!x) return std::unexpected(x.error());
                            if (*x == -std::numeric_limits<float>::infinity()) continue;
                            mask = *x;
                        }
                        double dot = 0, correction = 0;
                        for (std::size_t f = 0; f < depth; ++f) {
                            auto a = read_f32(q, Index4{b,h,r,f});
                            auto c = read_f32(k, Index4{b,kh,j,f});
                            if (!a) return std::unexpected(a.error());
                            if (!c) return std::unexpected(c.error());
                            const double term = static_cast<double>(*a) * *c, next = dot + term;
                            if (std::isfinite(dot) && std::isfinite(term))
                                correction += std::abs(dot) >= std::abs(term) ? (dot-next)+term : (term-next)+dot;
                            else correction = 0;
                            dot = next;
                        }
                        score[j] = (dot + correction) * scale + mask;
                        maximum = std::max(maximum, score[j]);
                        ++allowed;
                    }
                    if (!allowed) continue;
                    double denom = 0;
                    for (std::size_t j = 0; j < keys; ++j) if (score[j] != -inf) {
                        probability[j] = std::exp(score[j] - maximum);
                        denom += probability[j];
                    }
                    for (std::size_t j = 0; j < keys; ++j) probability[j] /= denom;
                    double weighted_dp = 0;
                    for (std::size_t j = 0; j < keys; ++j) if (probability[j] != 0) {
                        double x = 0;
                        for (std::size_t f = 0; f < value_depth; ++f) {
                            auto g = read_f32(upstream, Index4{b,h,r,f});
                            auto value = read_f32(v, Index4{b,kh,j,f});
                            if (!g) return std::unexpected(g.error());
                            if (!value) return std::unexpected(value.error());
                            x += static_cast<double>(*g) * *value;
                        }
                        dp[j] = x;
                        weighted_dp += probability[j] * x;
                    } else dp[j] = 0;
                    for (std::size_t j = 0; j < keys; ++j) {
                        ds[j] = probability[j] * (dp[j] - weighted_dp);
                        if (probability[j] != 0) for (std::size_t f = 0; f < value_depth; ++f) {
                            auto g = read_f32(upstream,Index4{b,h,r,f});
                            if (!g) return std::unexpected(g.error());
                            const auto offset=((b*kv_heads+kh)*keys+j)*value_depth+f;
                            const double term=probability[j]*static_cast<double>(*g);
                            const double old=value_gradient[offset],next=old+term;
                            value_correction[offset]+=std::abs(old)>=std::abs(term)?(old-next)+term:(term-next)+old;
                            value_gradient[offset]=next;
                        }
                        if (probability[j] == 0) continue;
                        for (std::size_t f = 0; f < depth; ++f) {
                            auto oldq = read_f32(mq, Index4{b,h,r,f});
                            auto oldk = read_f32(mk, Index4{b,kh,j,f});
                            auto qv = read_f32(q, Index4{b,h,r,f});
                            auto kv = read_f32(k, Index4{b,kh,j,f});
                            if (!oldq) return std::unexpected(oldq.error());
                            if (!oldk) return std::unexpected(oldk.error());
                            if (!qv) return std::unexpected(qv.error());
                            if (!kv) return std::unexpected(kv.error());
                            auto wq = write_f32(mq, Index4{b,h,r,f}, static_cast<float>(*oldq + ds[j] * *kv * scale));
                            auto wk = write_f32(mk, Index4{b,kh,j,f}, static_cast<float>(*oldk + ds[j] * *qv * scale));
                            if (!wq) return std::unexpected(wq.error());
                            if (!wk) return std::unexpected(wk.error());
                        }
                        if (mm) {
                            auto mi = broadcast_index(Index4{b,h,r,j}, options.additive_mask->layout.shape);
                            auto old = read_f32(*mm, mi);
                            if (!old) return std::unexpected(old.error());
                            auto wr = write_f32(*mm, mi, static_cast<float>(*old + ds[j]));
                            if (!wr) return std::unexpected(wr.error());
                        }
                    }
                }
        for(std::size_t i=0;i<value_gradient.size();++i) {
            if(options.stop_token.stop_requested())return detail::fail(ErrorCode::cancelled,"Attention backward cancelled");
            const auto value=value_gradient[i]+value_correction[i];
            if(!std::isfinite(value) || std::abs(value)>std::numeric_limits<float>::max())
                return detail::fail(ErrorCode::overflow,"Attention value gradient exceeds F32 range");
            auto status=detail::linear(mv,i,static_cast<float>(value));
            if(!status)return std::unexpected(status.error());
        }
        if(options.stop_token.stop_requested())return detail::fail(ErrorCode::cancelled,"Attention backward cancelled");
        return MultiheadAttentionBackwardResult{std::move(*dq), std::move(*dk), std::move(*dv), std::move(dm)};
    });
}

} // namespace cx::tensor
