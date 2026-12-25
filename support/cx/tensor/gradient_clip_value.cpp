// SPDX-License-Identifier: Apache-2.0
#include "gradient_clip_value.hpp"
#include "cpu_detail.hpp"
#include <cmath>
#include <limits>
#include <utility>

namespace cx::tensor {

Result<GradientClipValueResult> clip_grad_value(
    std::span<const TensorView> gradients, float bound,
    ClipValueNaNPolicy nan_policy) {
    return detail::guard([&]() -> Result<GradientClipValueResult> {
        if (!std::isfinite(bound) || bound < 0.0f)
            return detail::fail(ErrorCode::invalid_data,
                                "Gradient clipping bound must be finite and nonnegative");
        if (nan_policy != ClipValueNaNPolicy::reject &&
            nan_policy != ClipValueNaNPolicy::preserve)
            return detail::fail(ErrorCode::invalid_data, "Invalid gradient NaN policy");

        GradientClipValueResult result;
        result.gradients.reserve(gradients.size());
        for (const TensorView input : gradients) {
            auto valid = detail::f32_view(input);
            if (!valid) return std::unexpected(valid.error());
            auto output = Tensor::allocate(DType::f32, input.layout.shape);
            if (!output) return std::unexpected(output.error());

            // Traverse logical coordinates so borrowed strided layouts are supported.
            const auto& shape = input.layout.shape;
            bool empty = false;
            for (auto extent : shape) if (extent == 0) empty = true;
            Shape index(shape.size(), 0);
            while (!empty) {
                auto value = read_f32(input, index);
                if (!value) return std::unexpected(value.error());
                float clipped = *value;
                if (std::isnan(clipped)) {
                    if (nan_policy == ClipValueNaNPolicy::reject)
                        return detail::fail(ErrorCode::invalid_data, "NaN in gradient");
                } else if (clipped > bound || clipped < -bound) {
                    clipped = clipped > bound ? bound : -bound;
                    if (result.clipped_elements == std::numeric_limits<std::size_t>::max())
                        return detail::fail(ErrorCode::overflow, "Clipped element count overflow");
                    ++result.clipped_elements;
                }
                auto written = write_f32(output->view(), index, clipped);
                if (!written) return std::unexpected(written.error());
                std::size_t d = shape.size();
                while (d != 0) {
                    --d;
                    if (++index[d] < shape[d]) break;
                    index[d] = 0;
                }
                if (d == 0 && (shape.empty() || index[0] == 0)) break;
            }
            result.gradients.push_back(std::move(*output));
        }
        return result;
    });
}

Result<GradientClipNormResult> clip_grad_norm(std::span<const TensorView> gradients,
    double max_norm, std::stop_token stop) {
    return detail::guard([&]() -> Result<GradientClipNormResult> {
        if (!std::isfinite(max_norm) || max_norm < 0.0)
            return detail::fail(ErrorCode::invalid_data, "Gradient norm bound must be finite and nonnegative");
        if (stop.stop_requested())
            return detail::fail(ErrorCode::cancelled, "Gradient clipping cancelled");
        GradientClipNormResult result;
        for (const TensorView input:gradients) {
            if (auto status=detail::f32_view(input); !status) return std::unexpected(status.error());
            auto count=elements(input.shape()); if (!count) return std::unexpected(count.error());
            for (std::size_t i=0;i<*count;++i) {
                if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Gradient clipping cancelled");
                auto value=detail::linear(input,i); if (!value) return std::unexpected(value.error());
                if (!std::isfinite(*value))
                    return detail::fail(ErrorCode::invalid_data, "Global norm requires finite gradients");
                result.total_norm=std::hypot(result.total_norm,static_cast<double>(*value));
            }
        }
        if (result.total_norm > max_norm) result.scale=max_norm/result.total_norm;
        result.gradients.reserve(gradients.size());
        for (const TensorView input:gradients) {
            auto output=Tensor::allocate(DType::f32,input.shape()); if (!output) return std::unexpected(output.error());
            auto count=elements(input.shape()); if (!count) return std::unexpected(count.error());
            for (std::size_t i=0;i<*count;++i) {
                if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Gradient clipping cancelled");
                auto value=detail::linear(input,i); if (!value) return std::unexpected(value.error());
                auto status=detail::linear(output->view(),i,static_cast<float>(static_cast<double>(*value)*result.scale));
                if (!status) return std::unexpected(status.error());
            }
            result.gradients.push_back(std::move(*output));
        }
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Gradient clipping cancelled");
        return result;
    });
}

} // namespace cx::tensor
