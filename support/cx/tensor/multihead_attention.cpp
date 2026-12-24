// SPDX-License-Identifier: Apache-2.0
#include "multihead_attention.hpp"
#include "cpu_detail.hpp"
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace cx::tensor {

Result<Tensor> multihead_attention(TensorView q, TensorView k, TensorView v,
                                   MultiheadAttentionOptions options) {
    return detail::guard([&]() -> Result<Tensor> {
        for (auto input : {q, k, v}) {
            if (auto status = detail::f32_view(input); !status)
                return std::unexpected(status.error());
            if (input.layout.shape.size() != 4)
                return detail::fail(ErrorCode::invalid_shape, "Multihead attention requires rank four");
        }
        const auto& qs = q.layout.shape;
        const auto& ks = k.layout.shape;
        const auto& vs = v.layout.shape;
        const auto batches = qs[0], heads = qs[1], queries = qs[2], depth = qs[3];
        const auto kv_heads = ks[1], keys = ks[2], value_depth = vs[3];
        if (!heads || !kv_heads || !depth || heads % kv_heads)
            return detail::fail(ErrorCode::invalid_shape, "Invalid attention heads or depth");
        if (ks[0] != batches || vs[0] != batches || vs[1] != kv_heads ||
            vs[2] != keys || ks[3] != depth)
            return detail::fail(ErrorCode::incompatible_shape, "Incompatible attention dimensions");
        if (options.causal && queries && options.causal_offset >
            std::numeric_limits<std::size_t>::max() - (queries - 1))
            return detail::fail(ErrorCode::overflow, "Causal query position overflows");
        const Shape score_shape{batches, heads, queries, keys};
        if (options.additive_mask) {
            if (auto status = detail::f32_view(*options.additive_mask); !status)
                return std::unexpected(status.error());
            auto shape = broadcast_shape(score_shape, options.additive_mask->layout.shape);
            if (!shape || *shape != score_shape)
                return detail::fail(ErrorCode::incompatible_shape, "Attention mask cannot broadcast to scores");
        }
        if (options.stop_token.stop_requested())
            return detail::fail(ErrorCode::cancelled, "Attention cancelled");
        auto result = Tensor::allocate(DType::f32, {batches, heads, queries, value_depth}, options.max_bytes);
        if (!result) return std::unexpected(result.error());
        if (!batches || !queries || !value_depth || !keys) return std::move(*result);
        const auto output_bytes = result->view().storage.size();
        if (output_bytes > options.max_bytes ||
            keys > (options.max_bytes - output_bytes) / (sizeof(double) + sizeof(std::uint8_t)))
            return detail::fail(ErrorCode::allocation, "Attention workspace exceeds byte budget");
        std::vector<double> scores(keys);
        std::vector<std::uint8_t> allowed(keys);
        auto destination = result->view();
        const auto scale = 1.0 / std::sqrt(static_cast<double>(depth));
        const auto inf = std::numeric_limits<double>::infinity();
        for (std::size_t b = 0; b < batches; ++b)
            for (std::size_t h = 0; h < heads; ++h)
                for (std::size_t row = 0; row < queries; ++row) {
                    if (options.stop_token.stop_requested())
                        return detail::fail(ErrorCode::cancelled, "Attention cancelled");
                    const auto kh = h / (heads / kv_heads);
                    double maximum = -inf;
                    std::size_t count = 0, positive = 0;
                    bool nan = false;
                    for (std::size_t j = 0; j < keys; ++j) {
                        if (options.stop_token.stop_requested())
                            return detail::fail(ErrorCode::cancelled, "Attention cancelled");
                        allowed[j] = 0;
                        scores[j] = -inf;
                        if (options.causal && j > options.causal_offset + row) continue;
                        float mask = 0;
                        if (options.additive_mask) {
                            auto index = broadcast_index(std::array<std::size_t, 4>{b, h, row, j},
                                                         options.additive_mask->layout.shape);
                            auto element = read_f32(*options.additive_mask, index);
                            if (!element) return std::unexpected(element.error());
                            mask = *element;
                            if (mask == -std::numeric_limits<float>::infinity()) continue;
                        }
                        double dot = 0;
                        for (std::size_t f = 0; f < depth; ++f) {
                            auto a = read_f32(q, Shape{b, h, row, f});
                            if (!a) return std::unexpected(a.error());
                            auto c = read_f32(k, Shape{b, kh, j, f});
                            if (!c) return std::unexpected(c.error());
                            dot += static_cast<double>(*a) * static_cast<double>(*c);
                        }
                        const double score = dot * scale + mask;
                        scores[j] = score;
                        allowed[j] = 1;
                        ++count;
                        nan = nan || std::isnan(score);
                        positive += score == inf;
                        if (score > maximum) maximum = score;
                    }
                    if (count && !nan) {
                        double denominator = 0;
                        if (!positive && maximum != -inf)
                            for (std::size_t j = 0; j < keys; ++j)
                                if (allowed[j]) denominator += std::exp(scores[j] - maximum);
                        for (std::size_t j = 0; j < keys; ++j) if (allowed[j])
                            scores[j] = positive ? (scores[j] == inf ? 1.0 / static_cast<double>(positive) : 0.0)
                                : maximum == -inf ? 1.0 / static_cast<double>(count)
                                : std::exp(scores[j] - maximum) / denominator;
                    }
                    for (std::size_t f = 0; f < value_depth; ++f) {
                        if (options.stop_token.stop_requested())
                            return detail::fail(ErrorCode::cancelled, "Attention cancelled");
                        double value = nan ? std::numeric_limits<double>::quiet_NaN() : 0;
                        if (!nan) for (std::size_t j = 0; j < keys; ++j) if (allowed[j]) {
                            auto element = read_f32(v, Shape{b, kh, j, f});
                            if (!element) return std::unexpected(element.error());
                            value += scores[j] * static_cast<double>(*element);
                        }
                        auto written = write_f32(destination, Shape{b, h, row, f}, static_cast<float>(value));
                        if (!written) return std::unexpected(written.error());
                    }
                }
        return std::move(*result);
    });
}

} // namespace cx::tensor
