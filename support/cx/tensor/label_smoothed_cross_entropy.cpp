// SPDX-License-Identifier: Apache-2.0
#include "label_smoothed_cross_entropy.hpp"
#include "cpu_detail.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace cx::tensor {
namespace {

template<class Target>
Result<LossResult> compute(TensorView logits, std::span<const Target> targets,
                           const LabelSmoothedCrossEntropyOptions& options) {
    return detail::guard([&]() -> Result<LossResult> {
        if (auto status = detail::f32_view(logits); !status)
            return std::unexpected(status.error());
        const auto& shape = logits.layout.shape;
        const auto axis = options.class_axis;
        if (axis >= shape.size() || shape[axis] == 0)
            return detail::fail(ErrorCode::invalid_shape, "Invalid cross entropy class axis");
        if (!std::isfinite(options.smoothing) || options.smoothing < 0 || options.smoothing > 1)
            return detail::fail(ErrorCode::invalid_data, "Smoothing must be in [0,1]");
        const auto& policy = options.cross_entropy;
        if (policy.nonfinite_policy != NonfiniteLogitsPolicy::error ||
            (policy.empty_policy != EmptyLossPolicy::error && policy.empty_policy != EmptyLossPolicy::zero))
            return detail::fail(ErrorCode::unsupported, "Unknown cross entropy policy");
        Shape outer = shape;
        outer.erase(outer.begin() + axis);
        auto rows = elements(outer);
        if (!rows) return std::unexpected(rows.error());
        if (targets.size() != *rows)
            return detail::fail(ErrorCode::invalid_shape, "Cross entropy requires one target per row");
        const auto classes = shape[axis];
        std::size_t active = 0;
        for (const auto& entry : targets) {
            if (options.stop.stop_requested())
                return detail::fail(ErrorCode::cancelled, "Cross entropy cancelled");
            const std::optional<std::size_t> target = entry;
            if (!target || (policy.ignored_id && *target == *policy.ignored_id)) continue;
            if (*target >= classes)
                return detail::fail(ErrorCode::index, "Cross entropy target is outside classes");
            ++active;
        }
        if (options.stop.stop_requested())
            return detail::fail(ErrorCode::cancelled, "Cross entropy cancelled");
        auto gradient = Tensor::zeros(DType::f32, shape);
        if (!gradient) return std::unexpected(gradient.error());
        const double smooth = options.smoothing;
        const double uniform = smooth / static_cast<double>(classes);
        double loss = 0;
        for (std::size_t row = 0; row < *rows; ++row) {
            if (options.stop.stop_requested())
                return detail::fail(ErrorCode::cancelled, "Cross entropy cancelled");
            const std::optional<std::size_t> target = targets[row];
            const bool included = target && (!policy.ignored_id || *target != *policy.ignored_id);
            const auto index = index_from_linear(outer, row);
            double maximum = -std::numeric_limits<double>::infinity();
            for (std::size_t c = 0; c < classes; ++c) {
                auto value = read_f32(logits, detail::axis_index(shape, axis, index, c));
                if (!value) return std::unexpected(value.error());
                if (!std::isfinite(*value))
                    return detail::fail(ErrorCode::invalid_data, "Cross entropy logits must be finite");
                maximum = std::max(maximum, static_cast<double>(*value));
            }
            if (!included) continue;
            double other_than_maximum = 0, other_than_target = 0;
            bool removed_maximum = false;
            double row_loss = 0;
            for (std::size_t c = 0; c < classes; ++c) {
                auto value = read_f32(logits, detail::axis_index(shape, axis, index, c));
                if (!value) return std::unexpected(value.error());
                const double shifted = static_cast<double>(*value) - maximum;
                const double exponential=std::exp(shifted);
                if(c!=*target)other_than_target+=exponential;
                if(!removed_maximum&&shifted==0)removed_maximum=true;
                else other_than_maximum+=exponential;
                const double mass = uniform + (c == *target ? 1.0 - smooth : 0.0);
                row_loss -= mass * shifted;
            }
            const double denominator=1.0+other_than_maximum;
            loss += row_loss + std::log1p(other_than_maximum);
            for (std::size_t c = 0; c < classes; ++c) {
                const auto position = detail::axis_index(shape, axis, index, c);
                auto value = read_f32(logits, position);
                if (!value) return std::unexpected(value.error());
                const double probability = std::exp(static_cast<double>(*value) - maximum) / denominator;
                // The selected class derivative uses the complement of
                // its probability and target mass, without subtracting two
                // near-one values. This also retains very small smoothing.
                const double derivative=c==*target
                    ? (smooth-uniform)-other_than_target/denominator
                    : probability-uniform;
                auto written = write_f32(gradient->view(), position,
                    static_cast<float>(derivative / static_cast<double>(active)));
                if (!written) return std::unexpected(written.error());
            }
        }
        if (!active) {
            if (policy.empty_policy == EmptyLossPolicy::error)
                return detail::fail(ErrorCode::invalid_shape, "Cross entropy has no active targets");
            return LossResult{0.0f, std::move(*gradient)};
        }
        loss /= static_cast<double>(active);
        if (!std::isfinite(loss) || loss > std::numeric_limits<float>::max())
            return detail::fail(ErrorCode::overflow, "Cross entropy loss is outside finite f32");
        return LossResult{static_cast<float>(loss), std::move(*gradient)};
    });
}
} // namespace

Result<LossResult> label_smoothed_cross_entropy(TensorView logits,
    std::span<const std::optional<std::size_t>> targets,
    LabelSmoothedCrossEntropyOptions options) {
    return compute(logits, targets, options);
}

Result<LossResult> label_smoothed_cross_entropy(TensorView logits,
    std::span<const std::size_t> targets,
    LabelSmoothedCrossEntropyOptions options) {
    return compute(logits, targets, options);
}
} // namespace cx::tensor
