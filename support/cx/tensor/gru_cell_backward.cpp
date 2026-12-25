// SPDX-License-Identifier: Apache-2.0
#include "gru_cell_backward.hpp"
#include "cpu_detail.hpp"

#include <cmath>
#include <limits>
#include <string>
#include <vector>

namespace cx::tensor {
namespace {

Result<void> check_view(TensorView v, const Shape& shape, const char* name) {
    if (v.shape() != shape)
        return detail::fail(ErrorCode::incompatible_shape, std::string(name) + " has an incompatible shape");
    return detail::f32_view(v);
}

Result<float> at2(TensorView v, std::size_t i, std::size_t j) {
    const std::size_t ix[] = {i, j};
    return read_f32(v, ix);
}

Result<float> bias_at(const std::optional<TensorView>& v, std::size_t i) {
    if (!v) return 0.0f;
    const std::size_t ix[] = {i};
    return read_f32(*v, ix);
}

Result<void> add2(MutableTensorView v, std::size_t i, std::size_t j, float x) {
    const std::size_t ix[] = {i, j};
    auto old = read_f32(static_cast<TensorView>(v), ix);
    if (!old) return std::unexpected(old.error());
    return write_f32(v, ix, *old + x);
}

Result<void> add_bias(std::optional<Tensor>& v, std::size_t i, float x) {
    if (!v) return {};
    const std::size_t ix[] = {i};
    auto old = read_f32(v->view(), ix);
    if (!old) return std::unexpected(old.error());
    return write_f32(v->view(), ix, *old + x);
}

float sigmoid(float x) {
    if (x >= 0.0f) return 1.0f / (1.0f + std::exp(-x));
    const float e = std::exp(x);
    return e / (1.0f + e);
}

} // namespace

Result<GruCellBackwardResult> gru_cell_backward(
    TensorView input, TensorView previous_hidden, const GruWeights& weights,
    TensorView upstream, std::size_t max_bytes) {
    return detail::guard([&]() -> Result<GruCellBackwardResult> {
        if (input.shape().size() != 2 || previous_hidden.shape().size() != 2 ||
            weights.input.shape().size() != 2 || weights.recurrent.shape().size() != 2)
            return detail::fail(ErrorCode::invalid_shape, "recurrent tensors must have rank two");
        const auto batch = input.shape()[0];
        const auto in = input.shape()[1];
        const auto h = previous_hidden.shape()[1];
        if (!batch || !in || !h || previous_hidden.shape()[0] != batch)
            return detail::fail(ErrorCode::invalid_shape, "batch and feature dimensions must be positive and batches must match");
        if (h > std::numeric_limits<std::size_t>::max() / 3)
            return detail::fail(ErrorCode::overflow, "gate dimension overflows size_t");
        const auto rows = 3 * h;
        for (auto v : {input, previous_hidden, upstream, weights.input, weights.recurrent}) {
            auto s = detail::f32_view(v);
            if (!s) return std::unexpected(s.error());
        }
        auto s = check_view(upstream, Shape{batch, h}, "upstream");
        if (!s) return std::unexpected(s.error());
        s = check_view(weights.input, Shape{rows, in}, "input weights");
        if (!s) return std::unexpected(s.error());
        s = check_view(weights.recurrent, Shape{rows, h}, "recurrent weights");
        if (!s) return std::unexpected(s.error());
        for (const auto& bias : {weights.input_bias, weights.recurrent_bias}) {
            if (bias) {
                s = check_view(*bias, Shape{rows}, "bias");
                if (!s) return std::unexpected(s.error());
            }
        }

        auto dx = Tensor::zeros(DType::f32, Shape{batch, in}, max_bytes);
        if (!dx) return std::unexpected(dx.error());
        auto dh = Tensor::zeros(DType::f32, Shape{batch, h}, max_bytes);
        if (!dh) return std::unexpected(dh.error());
        auto dwi = Tensor::zeros(DType::f32, Shape{rows, in}, max_bytes);
        if (!dwi) return std::unexpected(dwi.error());
        auto dwh = Tensor::zeros(DType::f32, Shape{rows, h}, max_bytes);
        if (!dwh) return std::unexpected(dwh.error());
        GruCellBackwardResult result{std::move(*dx), std::move(*dh),
                                     std::move(*dwi), std::move(*dwh), {}, {}};
        if (weights.input_bias) {
            auto t = Tensor::zeros(DType::f32, Shape{rows}, max_bytes);
            if (!t) return std::unexpected(t.error());
            result.input_bias.emplace(std::move(*t));
        }
        if (weights.recurrent_bias) {
            auto t = Tensor::zeros(DType::f32, Shape{rows}, max_bytes);
            if (!t) return std::unexpected(t.error());
            result.recurrent_bias.emplace(std::move(*t));
        }

        std::vector<float> r(h), n(h), rh(h);
        std::vector<double> z(h), complement(h), z_slope(h), r_slope(h), dz(h), dr(h), dn(h);
        const auto sigmoid_slope=[](float x) {
            const double t=std::exp(-std::abs(static_cast<double>(x)));
            return t/((1+t)*(1+t));
        };
        const auto tanh_slope=[](float x) {
            const double t=std::exp(-2*std::abs(static_cast<double>(x)));
            return 4*t/((1+t)*(1+t));
        };
        auto affine = [&](std::size_t b, std::size_t row, bool candidate) -> Result<float> {
            double a=0, correction=0;
            auto add=[&](double term) {
                const double next=a+term;
                if(std::isfinite(a)&&std::isfinite(term))
                    correction+=std::abs(a)>=std::abs(term)?(a-next)+term:(term-next)+a;
                else correction=0;
                a=next;
            };
            for (std::size_t j = 0; j < in; ++j) {
                auto x = at2(input, b, j); if (!x) return std::unexpected(x.error());
                auto w = at2(weights.input, row, j); if (!w) return std::unexpected(w.error());
                add(static_cast<double>(*x)* *w);
            }
            for (std::size_t j = 0; j < h; ++j) {
                auto p = at2(previous_hidden, b, j); if (!p) return std::unexpected(p.error());
                auto w = at2(weights.recurrent, row, j); if (!w) return std::unexpected(w.error());
                add(static_cast<double>(candidate ? rh[j] : *p)* *w);
            }
            auto bi = bias_at(weights.input_bias, row); if (!bi) return std::unexpected(bi.error());
            auto bh = bias_at(weights.recurrent_bias, row); if (!bh) return std::unexpected(bh.error());
            add(*bi);add(*bh);return static_cast<float>(a+correction);
        };
        for (std::size_t b = 0; b < batch; ++b) {
            for (std::size_t j = 0; j < h; ++j) {
                auto az = affine(b, j, false); if (!az) return std::unexpected(az.error());
                auto ar = affine(b, h + j, false); if (!ar) return std::unexpected(ar.error());
                z[j] = 1.0/(1.0+std::exp(-static_cast<double>(*az)));
                complement[j] = 1.0/(1.0+std::exp(static_cast<double>(*az)));
                z_slope[j] = sigmoid_slope(*az);
                r_slope[j] = sigmoid_slope(*ar);
                r[j] = sigmoid(*ar);
                auto p = at2(previous_hidden, b, j); if (!p) return std::unexpected(p.error());
                rh[j] = r[j] * *p;
            }
            for (std::size_t j = 0; j < h; ++j) {
                auto an = affine(b, 2 * h + j, true); if (!an) return std::unexpected(an.error());
                n[j] = std::tanh(*an);
                auto p = at2(previous_hidden, b, j); if (!p) return std::unexpected(p.error());
                auto g = at2(upstream, b, j); if (!g) return std::unexpected(g.error());
                // output = z * previous_hidden + (1 - z) * candidate
                dz[j] = static_cast<double>(*g) * (static_cast<double>(*p) - n[j]) * z_slope[j];
                dn[j] = *g * complement[j] * tanh_slope(*an);
                s = add2(result.previous_hidden.view(), b, j, *g * z[j]);
                if (!s) return std::unexpected(s.error());
            }
            // Propagate through the candidate recurrent matrix to reset_hidden.
            for (std::size_t k = 0; k < h; ++k) {
                double v = 0.0;
                for (std::size_t j = 0; j < h; ++j) {
                    auto w = at2(weights.recurrent, 2 * h + j, k);
                    if (!w) return std::unexpected(w.error());
                    v += dn[j] * *w;
                }
                auto p = at2(previous_hidden, b, k); if (!p) return std::unexpected(p.error());
                dr[k] = v * *p * r_slope[k];
                s = add2(result.previous_hidden.view(), b, k, v * r[k]);
                if (!s) return std::unexpected(s.error());
            }
            for (std::size_t row = 0; row < rows; ++row) {
                const double d = row < h ? dz[row] : row < 2 * h ? dr[row - h] : dn[row - 2 * h];
                s = add_bias(result.input_bias, row, d); if (!s) return std::unexpected(s.error());
                s = add_bias(result.recurrent_bias, row, d); if (!s) return std::unexpected(s.error());
                for (std::size_t j = 0; j < in; ++j) {
                    auto x = at2(input, b, j); if (!x) return std::unexpected(x.error());
                    auto w = at2(weights.input, row, j); if (!w) return std::unexpected(w.error());
                    s = add2(result.input_weights.view(), row, j, d * *x); if (!s) return std::unexpected(s.error());
                    s = add2(result.input.view(), b, j, d * *w); if (!s) return std::unexpected(s.error());
                }
                for (std::size_t j = 0; j < h; ++j) {
                    auto p = at2(previous_hidden, b, j); if (!p) return std::unexpected(p.error());
                    auto w = at2(weights.recurrent, row, j); if (!w) return std::unexpected(w.error());
                    const bool candidate = row >= 2 * h;
                    s = add2(result.recurrent_weights.view(), row, j, d * (candidate ? rh[j] : *p));
                    if (!s) return std::unexpected(s.error());
                    if (!candidate) {
                        s = add2(result.previous_hidden.view(), b, j, d * *w);
                        if (!s) return std::unexpected(s.error());
                    }
                }
            }
        }
        return result;
    });
}

} // namespace cx::tensor
