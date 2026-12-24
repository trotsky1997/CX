#include "grouped_attention.hpp"
#include "cpu_detail.hpp"
#include <array>
#include <cmath>
#include <limits>

namespace cx::tensor {

Result<Tensor> grouped_attention(
    TensorView query, TensorView key, TensorView value,
    GroupedAttentionOptions options) {
    return detail::guard([&]() -> Result<Tensor> {
        for (const auto& input : {query, key, value}) {
            auto status = detail::f32_view(input);
            if (!status) return std::unexpected(status.error());
            if (input.shape().size() != 4)
                return detail::fail(ErrorCode::bounds, "Grouped attention requires rank-four inputs");
        }
        const auto& q = query.shape();
        const auto& k = key.shape();
        const auto& v = value.shape();
        if (q[0] != k[0] || q[0] != v[0] || k[1] != v[1] ||
            k[2] != v[2] || q[3] != k[3] || q[3] == 0 ||
            k[1] == 0 || q[1] == 0 || q[1] % k[1] != 0)
            return detail::fail(ErrorCode::bounds, "Incompatible grouped attention shapes");

        const std::array<std::size_t, 4> score_shape{q[0], q[1], q[2], k[2]};
        if (options.additive_mask) {
            const auto& mask = *options.additive_mask;
            auto status = detail::f32_view(mask);
            if (!status) return std::unexpected(status.error());
            const auto& m = mask.shape();
            if (m.size() > 4)
                return detail::fail(ErrorCode::bounds, "Attention mask rank exceeds four");
            for (std::size_t i = 0; i < m.size(); ++i) {
                const auto extent = score_shape[4 - m.size() + i];
                if (m[i] != 1 && m[i] != extent)
                    return detail::fail(ErrorCode::bounds, "Attention mask cannot broadcast to scores");
            }
        }

        auto output = Tensor::allocate(DType::f32, {q[0], q[1], q[2], v[3]}, options.max_bytes);
        if (!output) return std::unexpected(output.error());
        if (q[0] == 0 || q[2] == 0 || v[3] == 0) return output;
        auto out = output->view();
        const auto group_size = q[1] / k[1];
        const double scale = 1.0 / std::sqrt(static_cast<double>(q[3]));
        const double inf = std::numeric_limits<double>::infinity();

        for (std::size_t b = 0; b < q[0]; ++b) {
            for (std::size_t h = 0; h < q[1]; ++h) {
                const auto kh = h / group_size;
                for (std::size_t i = 0; i < q[2]; ++i) {
                    // A disengaged score denotes a hard exclusion. Recompute scores
                    // on each pass to avoid allocating a key-length workspace.
                    auto score = [&](std::size_t j) -> Result<std::optional<double>> {
                        if (options.causal && j > i && j - i > options.causal_offset)
                            return std::optional<double>{};
                        double mask_value = 0;
                        if (options.additive_mask) {
                            const auto& mask = *options.additive_mask;
                            const auto& shape = mask.shape();
                            const std::array<std::size_t, 4> full{b, h, i, j};
                            Shape index(shape.size());
                            for (std::size_t d = 0; d < shape.size(); ++d)
                                index[d] = shape[d] == 1 ? 0 : full[4 - shape.size() + d];
                            auto m = read_f32(mask, index);
                            if (!m) return std::unexpected(m.error());
                            mask_value = *m;
                            if (mask_value == -inf) return std::optional<double>{};
                        }
                        double dot = 0;
                        for (std::size_t d = 0; d < q[3]; ++d) {
                            const std::array<std::size_t, 4> qi{b, h, i, d};
                            const std::array<std::size_t, 4> ki{b, kh, j, d};
                            auto a = read_f32(query, qi);
                            if (!a) return std::unexpected(a.error());
                            auto c = read_f32(key, ki);
                            if (!c) return std::unexpected(c.error());
                            dot += static_cast<double>(*a) * *c;
                        }
                        return std::optional<double>{dot * scale + mask_value};
                    };

                    double maximum = -inf;
                    std::size_t allowed = 0, positive_infinities = 0;
                    bool has_nan = false;
                    for (std::size_t j = 0; j < k[2]; ++j) {
                        auto s = score(j);
                        if (!s) return std::unexpected(s.error());
                        if (!*s) continue;
                        ++allowed;
                        const double x = **s;
                        if (std::isnan(x)) has_nan = true;
                        else if (x == inf) ++positive_infinities;
                        if (x > maximum) maximum = x;
                    }
                    auto weight = [&](double x) {
                        if (positive_infinities) return x == inf ? 1.0 : 0.0;
                        if (maximum == -inf) return 1.0;
                        return std::exp(x - maximum);
                    };
                    double denominator = 0;
                    if (allowed && !has_nan) {
                        for (std::size_t j = 0; j < k[2]; ++j) {
                            auto s = score(j);
                            if (!s) return std::unexpected(s.error());
                            if (*s) denominator += weight(**s);
                        }
                    }
                    for (std::size_t d = 0; d < v[3]; ++d) {
                        double result = 0;
                        if (has_nan) {
                            result = std::numeric_limits<double>::quiet_NaN();
                        } else if (allowed) {
                            for (std::size_t j = 0; j < k[2]; ++j) {
                                auto s = score(j);
                                if (!s) return std::unexpected(s.error());
                                if (!*s) continue;
                                const std::array<std::size_t, 4> vi{b, kh, j, d};
                                auto x = read_f32(value, vi);
                                if (!x) return std::unexpected(x.error());
                                result += (weight(**s) / denominator) * *x;
                            }
                        }
                        const std::array<std::size_t, 4> oi{b, h, i, d};
                        auto status = write_f32(out, oi, static_cast<float>(result));
                        if (!status) return std::unexpected(status.error());
                    }
                }
            }
        }
        return output;
    });
}

} // namespace cx::tensor
