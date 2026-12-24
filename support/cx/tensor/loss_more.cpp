// SPDX-License-Identifier: Apache-2.0
#include "loss_more.hpp"
#include "cpu_detail.hpp"

#include <cmath>
#include <limits>
#include <utility>

namespace cx::tensor {
namespace {

enum class MeanLossKind { bce, absolute, huber };

Result<LossResult> evaluate_mean_loss(TensorView prediction, TensorView target,
                                     MeanLossKind kind, float delta,
                                     MeanLossOptions options) {
    return detail::guard([&]() -> Result<LossResult> {
        if (auto status = detail::f32_view(prediction); !status)
            return std::unexpected(status.error());
        if (auto status = detail::f32_view(target); !status)
            return std::unexpected(status.error());
        if (prediction.layout.shape != target.layout.shape)
            return detail::fail(ErrorCode::incompatible_shape, "Loss input shapes differ");
        if ((options.empty_policy != EmptyLossPolicy::error &&
             options.empty_policy != EmptyLossPolicy::zero) ||
            options.nonfinite_policy != NonfiniteLossPolicy::error)
            return detail::fail(ErrorCode::unsupported, "Unknown mean loss policy");
        if (kind == MeanLossKind::huber && (!std::isfinite(delta) || delta <= 0))
            return detail::fail(ErrorCode::invalid_data, "Huber delta must be finite and positive");

        const Shape& shape = prediction.layout.shape;
        auto count = elements(shape);
        if (!count) return std::unexpected(count.error());
        if (*count == 0 && options.empty_policy == EmptyLossPolicy::error)
            return detail::fail(ErrorCode::invalid_shape, "Mean loss input is empty");
        auto gradient = Tensor::zeros(DType::f32, shape);
        if (!gradient) return std::unexpected(gradient.error());
        if (*count == 0) return LossResult{0.0f, std::move(*gradient)};

        const double n = static_cast<double>(*count);
        const double d = static_cast<double>(delta);
        double sum = 0.0;
        for (std::size_t i = 0; i < *count; ++i) {
            const Shape index = index_from_linear(shape, i);
            auto p = read_f32(prediction, index);
            if (!p) return std::unexpected(p.error());
            auto t = read_f32(target, index);
            if (!t) return std::unexpected(t.error());
            if (!std::isfinite(*p) || !std::isfinite(*t))
                return detail::fail(ErrorCode::invalid_data, "Loss inputs must be finite");
            const double x = static_cast<double>(*p);
            const double y = static_cast<double>(*t);
            double loss = 0.0;
            double derivative = 0.0;
            if (kind == MeanLossKind::bce) {
                if (y < 0.0 || y > 1.0)
                    return detail::fail(ErrorCode::invalid_data, "BCE targets must be in [0, 1]");
                const double e = std::exp(-std::abs(x));
                const double tail = e / (1.0 + e);
                // Keep the small positive loss and gradient for confident,
                // correctly classified logits without subtracting near equals.
                loss = (x >= 0.0 ? (1.0 - y) * x : -y * x) + std::log1p(e);
                derivative = x >= 0.0 ? (1.0 - y) - tail : tail - y;
            } else {
                const double difference = x - y;
                const double magnitude = std::abs(difference);
                if (kind == MeanLossKind::absolute) {
                    loss = magnitude;
                    // Choose the zero subgradient at equality.
                    derivative = difference > 0.0 ? 1.0 : (difference < 0.0 ? -1.0 : 0.0);
                } else if (magnitude <= d) {
                    loss = 0.5 * difference * difference;
                    derivative = difference;
                } else {
                    loss = d * (magnitude - 0.5 * d);
                    derivative = std::copysign(d, difference);
                }
            }
            sum += loss;
            derivative /= n;
            if (!std::isfinite(derivative) ||
                std::abs(derivative) > std::numeric_limits<float>::max())
                return detail::fail(ErrorCode::overflow, "Mean loss gradient is outside finite F32");
            auto written = write_f32(gradient->view(), index, static_cast<float>(derivative));
            if (!written) return std::unexpected(written.error());
        }
        const double mean = sum / n;
        if (!std::isfinite(mean) || mean > std::numeric_limits<float>::max())
            return detail::fail(ErrorCode::overflow, "Mean loss is outside finite F32");
        return LossResult{static_cast<float>(mean), std::move(*gradient)};
    });
}

} // namespace

Result<LossResult> mean_bce_with_logits(TensorView logits, TensorView target,
                                        MeanLossOptions options) {
    return evaluate_mean_loss(std::move(logits), std::move(target), MeanLossKind::bce, 0.0f, options);
}

Result<LossResult> mean_absolute_error(TensorView prediction, TensorView target,
                                      MeanLossOptions options) {
    return evaluate_mean_loss(std::move(prediction), std::move(target), MeanLossKind::absolute, 0.0f, options);
}

Result<LossResult> mean_huber_loss(TensorView prediction, TensorView target,
                                  float delta, MeanLossOptions options) {
    return evaluate_mean_loss(std::move(prediction), std::move(target), MeanLossKind::huber, delta, options);
}

} // namespace cx::tensor
