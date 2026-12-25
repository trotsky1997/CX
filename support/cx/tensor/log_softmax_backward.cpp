// SPDX-License-Identifier: Apache-2.0
#include "log_softmax_backward.hpp"
#include "cpu_detail.hpp"
#include <cmath>

namespace cx::tensor {

Result<Tensor> log_softmax_backward(
    TensorView y, TensorView dy, std::size_t axis,
    std::size_t max_bytes, std::stop_token stop) {
    return detail::guard([&]() -> Result<Tensor> {
        if (auto r = detail::f32_view(y); !r) return std::unexpected(r.error());
        if (auto r = detail::f32_view(dy); !r) return std::unexpected(r.error());
        const auto& shape = y.layout.shape;
        if (shape != dy.layout.shape)
            return detail::fail(ErrorCode::invalid_shape,
                                "Log-softmax gradient shape must match output shape");
        if (axis >= shape.size())
            return detail::fail(ErrorCode::invalid_axis,
                                "Log-softmax backward axis is outside rank");
        if (stop.stop_requested())
            return detail::fail(ErrorCode::cancelled, "Log-softmax backward cancelled");

        auto output = Tensor::allocate(DType::f32, shape, max_bytes);
        if (!output) return std::unexpected(output.error());
        const std::size_t width = shape[axis];
        if (width == 0) return std::move(*output);

        Shape outer = shape;
        outer.erase(outer.begin() + static_cast<std::ptrdiff_t>(axis));
        auto count = elements(outer);
        if (!count) return std::unexpected(count.error());
        auto destination = output->view();
        for (std::size_t slice = 0; slice < *count; ++slice) {
            if (stop.stop_requested())
                return detail::fail(ErrorCode::cancelled, "Log-softmax backward cancelled");
            const Shape base = index_from_linear(outer, slice);
            double sum = 0.0, correction = 0.0;
            for (std::size_t k = 0; k < width; ++k) {
                if (stop.stop_requested())
                    return detail::fail(ErrorCode::cancelled, "Log-softmax backward cancelled");
                auto g = read_f32(dy, detail::axis_index(shape, axis, base, k));
                if (!g) return std::unexpected(g.error());
                const double v = *g, next = sum + v;
                if (std::isfinite(sum) && std::isfinite(v))
                    correction += std::abs(sum) >= std::abs(v) ? (sum-next)+v : (v-next)+sum;
                else
                    correction = 0.0;
                sum = next;
            }
            sum += correction;
            for (std::size_t k = 0; k < width; ++k) {
                if (stop.stop_requested())
                    return detail::fail(ErrorCode::cancelled, "Log-softmax backward cancelled");
                const Shape index = detail::axis_index(shape, axis, base, k);
                auto value = read_f32(y, index);
                if (!value) return std::unexpected(value.error());
                auto g = read_f32(dy, index);
                if (!g) return std::unexpected(g.error());
                const double dx = static_cast<double>(*g) -
                    std::exp(static_cast<double>(*value)) * sum;
                auto written = write_f32(destination, index, static_cast<float>(dx));
                if (!written) return std::unexpected(written.error());
            }
        }
        return std::move(*output);
    });
}

} // namespace cx::tensor
