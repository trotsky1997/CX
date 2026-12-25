// SPDX-License-Identifier: Apache-2.0
#include "norm_backward.hpp"
#include "cpu_detail.hpp"
#include <cmath>
#include <limits>

namespace cx::tensor {
namespace {
struct Sum {
    double value=0, correction=0;
    void add(double term) {
        const double next=value+term;
        if(std::isfinite(value)&&std::isfinite(term))
            correction+=std::abs(value)>=std::abs(term)?(value-next)+term:(term-next)+value;
        else correction=0.0;
        value=next;
    }
    double result()const{return value+correction;}
};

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
                if(stop.stop_requested())return detail::fail(ErrorCode::cancelled,"Normalization backward cancelled");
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
            Sum sum_dy, projection;
            for (std::size_t k = 0; k < width; ++k) {
                if(stop.stop_requested())return detail::fail(ErrorCode::cancelled,"Normalization backward cancelled");
                const auto index = detail::axis_index(shape, axis, base, k);
                auto dy = read_f32(output_gradient, index);
                auto x = read_f32(input, index);
                if (!dy) return std::unexpected(dy.error());
                if (!x) return std::unexpected(x.error());
                const double centered_x=static_cast<double>(*x)-(centered?mean:0.0);
                sum_dy.add(static_cast<double>(*dy));
                projection.add(static_cast<double>(*dy)*centered_x);
            }
            // Raw projection avoids normalizing each operand twice and
            // leaving a spurious radial gradient from rounded intermediates.
            const double n=static_cast<double>(width);
            const double projection_scale=projection.result()/n*inverse*inverse;
            for (std::size_t k = 0; k < width; ++k) {
                if(stop.stop_requested())return detail::fail(ErrorCode::cancelled,"Normalization backward cancelled");
                const auto index = detail::axis_index(shape, axis, base, k);
                auto dy = read_f32(output_gradient, index);
                auto x = read_f32(input, index);
                if (!dy) return std::unexpected(dy.error());
                if (!x) return std::unexpected(x.error());
                const double centered_x=static_cast<double>(*x)-(centered?mean:0.0);
                const double dx=inverse*(static_cast<double>(*dy)-
                    (centered?sum_dy.result()/n:0.0)-centered_x*projection_scale);
                auto written = write_f32(destination, index, static_cast<float>(dx));
                if (!written) return std::unexpected(written.error());
            }
        }
        if(stop.stop_requested())return detail::fail(ErrorCode::cancelled,"Normalization backward cancelled");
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
