// SPDX-License-Identifier: Apache-2.0
#include "norm_backward.hpp"
#include "cpu_detail.hpp"
#include <cmath>
#include <limits>

namespace cx::tensor {
namespace {

Result<Tensor> normalize_backward(TensorView input,
                                  TensorView output_gradient,
                                  std::size_t axis,
                                  float epsilon,
                                  bool centered,
                                  std::stop_token stop) {
    return detail::guard([&]() -> Result<Tensor> {
        if (auto r = detail::f32_view(input); !r)
            return std::unexpected(r.error());
        if (auto r = detail::f32_view(output_gradient); !r)
            return std::unexpected(r.error());
        const auto& shape = input.layout.shape;
        if (axis >= shape.size())
            return detail::fail(ErrorCode::invalid_axis, "Normalization axis is outside rank");
        if (!std::isfinite(epsilon) || epsilon < 0)
            return detail::fail(ErrorCode::invalid_data, "Normalization epsilon must be finite and nonnegative");
        if (output_gradient.layout.shape != shape)
            return detail::fail(ErrorCode::invalid_shape, "Normalization output gradient shape must match input shape");

        if(stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Normalization backward cancelled");
        auto output = Tensor::allocate(DType::f32, shape);
        if (!output) return std::unexpected(output.error());
        const std::size_t width = shape[axis];
        if (width == 0) return std::move(*output);
        Shape outer = shape;
        outer.erase(outer.begin() + static_cast<std::ptrdiff_t>(axis));
        auto count = elements(outer);
        if (!count) return std::unexpected(count.error());
        auto destination = output->view();

        for (std::size_t i = 0; i < *count; ++i) {
            if (stop.stop_requested())
                return detail::fail(ErrorCode::cancelled, "Normalization backward cancelled");
            const Shape base = index_from_linear(outer, i);
            double mean = 0.0;
            double m2 = 0.0;
            double squares = 0.0;
            for (std::size_t k = 0; k < width; ++k) {
                const auto index = detail::axis_index(shape, axis, base, k);
                auto value = read_f32(input, index);
                if (!value) return std::unexpected(value.error());
                const double x = *value;
                const double delta = x - mean;
                mean += delta / static_cast<double>(k + 1);
                m2 += delta * (x - mean);
                squares += x * x;
            }
            const double variance = (centered ? m2 : squares) / static_cast<double>(width);
            const double inverse = 1.0 / std::sqrt(variance + static_cast<double>(epsilon));
            double sum_dy = 0.0;
            double sum_dy_xhat = 0.0;
            for (std::size_t k = 0; k < width; ++k) {
                const auto index = detail::axis_index(shape, axis, base, k);
                auto dy = read_f32(output_gradient, index);
                auto x = read_f32(input, index);
                if (!dy) return std::unexpected(dy.error());
                if (!x) return std::unexpected(x.error());
                const double xhat = (static_cast<double>(*x) - (centered ? mean : 0.0)) * inverse;
                sum_dy += static_cast<double>(*dy);
                sum_dy_xhat += static_cast<double>(*dy) * xhat;
            }
            for (std::size_t k = 0; k < width; ++k) {
                const auto index = detail::axis_index(shape, axis, base, k);
                auto dy = read_f32(output_gradient, index);
                auto x = read_f32(input, index);
                if (!dy) return std::unexpected(dy.error());
                if (!x) return std::unexpected(x.error());
                const double xhat = (static_cast<double>(*x) - (centered ? mean : 0.0)) * inverse;
                double dx;
                if (centered) {
                    dx = inverse / static_cast<double>(width) *
                         (static_cast<double>(width) * static_cast<double>(*dy) - sum_dy - xhat * sum_dy_xhat);
                } else {
                    dx = inverse * (static_cast<double>(*dy) - xhat * sum_dy_xhat / static_cast<double>(width));
                }
                auto written = write_f32(destination, index, static_cast<float>(dx));
                if (!written) return std::unexpected(written.error());
            }
        }
        return std::move(*output);
    });
}

} // namespace

Result<Tensor> layer_norm_backward(TensorView input,
                                   TensorView output_gradient,
                                   std::size_t axis,
                                   float epsilon,
                                   std::stop_token stop) {
    return normalize_backward(input, output_gradient, axis, epsilon, true, stop);
}

Result<Tensor> rms_norm_backward(TensorView input,
                                 TensorView output_gradient,
                                 std::size_t axis,
                                 float epsilon,
                                 std::stop_token stop) {
    return normalize_backward(input, output_gradient, axis, epsilon, false, stop);
}

} // namespace cx::tensor
