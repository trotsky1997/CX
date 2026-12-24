// SPDX-License-Identifier: Apache-2.0
#include "resize2d_backward.hpp"
#include "cpu_detail.hpp"
#include <utility>

namespace cx::tensor {
namespace {

// Match the coordinate calculation and rounding used by resize2d.cpp.
struct Sample {
    std::size_t lo;
    std::size_t hi;
    double fraction;
};

Sample sample_axis(std::size_t index, std::size_t input_size,
                   std::size_t output_size, Resize2dCoordinates mode) {
    if (input_size == 1) return {0, 0, 0.0};
    const long double last = static_cast<long double>(input_size - 1);
    long double coordinate;
    if (mode == Resize2dCoordinates::align_corners) {
        coordinate = output_size == 1 ? 0.0L :
            static_cast<long double>(index) * last /
                static_cast<long double>(output_size - 1);
    } else {
        coordinate = (static_cast<long double>(index) + 0.5L) *
            static_cast<long double>(input_size) /
            static_cast<long double>(output_size) - 0.5L;
    }
    if (coordinate <= 0.0L) return {0, 1, 0.0};
    if (coordinate >= last) return {input_size - 1, input_size - 1, 0.0};
    const auto lo = static_cast<std::size_t>(coordinate);
    if (lo >= input_size - 1) return {input_size - 1, input_size - 1, 0.0};
    return {lo, lo + 1, static_cast<double>(coordinate - static_cast<long double>(lo))};
}

std::size_t nearest_index(const Sample& sample) {
    return sample.fraction >= 0.5 ? sample.hi : sample.lo;
}

} // namespace

Result<Tensor> resize2d_backward(TensorView input, TensorView output_gradient,
    const Resize2dOptions& options, Resize2dMethod method,
    std::size_t max_bytes, std::stop_token stop) {
    return detail::guard([&]() -> Result<Tensor> {
        if (stop.stop_requested())
            return detail::fail(ErrorCode::cancelled, "Resize backward cancelled");
        if (method != Resize2dMethod::nearest && method != Resize2dMethod::bilinear)
            return detail::fail(ErrorCode::unsupported, "Unsupported resize method");
        auto expected = resize2d_shape(input.shape(), options);
        if (!expected) return std::unexpected(expected.error());
        if (output_gradient.shape() != *expected)
            return detail::fail(ErrorCode::invalid_shape, "Resize gradient shape mismatch");
        auto valid_input = detail::f32_view(input);
        if (!valid_input) return std::unexpected(valid_input.error());
        auto valid_gradient = detail::f32_view(output_gradient);
        if (!valid_gradient) return std::unexpected(valid_gradient.error());
        auto result = Tensor::allocate(DType::f32, input.shape(), max_bytes);
        if (!result) return std::unexpected(result.error());
        auto destination = result->view();
        const auto& dims = input.shape();
        if (dims[0] == 0 || dims[1] == 0) return result;

        Shape source_index(4), target_index(4);
        // Initialize explicitly so accumulation does not depend on allocation contents.
        for (std::size_t n = 0; n < dims[0]; ++n) {
            source_index[0] = n;
            for (std::size_t c = 0; c < dims[1]; ++c) {
                source_index[1] = c;
                for (std::size_t y = 0; y < dims[2]; ++y) {
                    if (stop.stop_requested())
                        return detail::fail(ErrorCode::cancelled, "Resize backward cancelled");
                    source_index[2] = y;
                    for (std::size_t x = 0; x < dims[3]; ++x) {
                        if ((x & 1023u) == 0 && stop.stop_requested())
                            return detail::fail(ErrorCode::cancelled, "Resize backward cancelled");
                        source_index[3] = x;
                        auto written = write_f32(destination, source_index, 0.0f);
                        if (!written) return std::unexpected(written.error());
                    }
                }
            }
        }

        // Accumulate into logical source indices, even when input storage aliases.
        auto add = [&](std::size_t y, std::size_t x, double contribution) -> Result<void> {
            source_index[2] = y;
            source_index[3] = x;
            auto previous = read_f32(destination, source_index);
            if (!previous) return std::unexpected(previous.error());
            return write_f32(destination, source_index,
                             static_cast<float>(static_cast<double>(*previous) + contribution));
        };
        for (std::size_t n = 0; n < dims[0]; ++n) {
            source_index[0] = target_index[0] = n;
            for (std::size_t c = 0; c < dims[1]; ++c) {
                source_index[1] = target_index[1] = c;
                for (std::size_t y = 0; y < options.output_h; ++y) {
                    if (stop.stop_requested())
                        return detail::fail(ErrorCode::cancelled, "Resize backward cancelled");
                    target_index[2] = y;
                    const auto sy = sample_axis(y, dims[2], options.output_h, options.coordinates);
                    for (std::size_t x = 0; x < options.output_w; ++x) {
                        if ((x & 1023u) == 0 && stop.stop_requested())
                            return detail::fail(ErrorCode::cancelled, "Resize backward cancelled");
                        target_index[3] = x;
                        const auto sx = sample_axis(x, dims[3], options.output_w, options.coordinates);
                        auto gradient = read_f32(output_gradient, target_index);
                        if (!gradient) return std::unexpected(gradient.error());
                        if (method == Resize2dMethod::nearest) {
                            auto written = add(nearest_index(sy), nearest_index(sx), *gradient);
                            if (!written) return std::unexpected(written.error());
                            continue;
                        }
                        // Skip unused neighbors, including at clamped borders.
                        // This also prevents zero weights from propagating NaNs.
                        const double g = *gradient;
                        const double wy0 = 1.0 - sy.fraction;
                        const double wy1 = sy.fraction;
                        const double wx0 = 1.0 - sx.fraction;
                        const double wx1 = sx.fraction;
                        auto written = add(sy.lo, sx.lo, g * wy0 * wx0);
                        if (!written) return std::unexpected(written.error());
                        if (wx1 != 0.0) {
                            written = add(sy.lo, sx.hi, g * wy0 * wx1);
                            if (!written) return std::unexpected(written.error());
                        }
                        if (wy1 != 0.0) {
                            written = add(sy.hi, sx.lo, g * wy1 * wx0);
                            if (!written) return std::unexpected(written.error());
                            if (wx1 != 0.0) {
                                written = add(sy.hi, sx.hi, g * wy1 * wx1);
                                if (!written) return std::unexpected(written.error());
                            }
                        }
                    }
                }
            }
        }
        return result;
    });
}

Result<Tensor> resize2d_nearest_backward(TensorView input, TensorView output_gradient,
    const Resize2dOptions& options, std::size_t max_bytes, std::stop_token stop) {
    return resize2d_backward(std::move(input), std::move(output_gradient), options,
                             Resize2dMethod::nearest, max_bytes, stop);
}

Result<Tensor> resize2d_bilinear_backward(TensorView input, TensorView output_gradient,
    const Resize2dOptions& options, std::size_t max_bytes, std::stop_token stop) {
    return resize2d_backward(std::move(input), std::move(output_gradient), options,
                             Resize2dMethod::bilinear, max_bytes, stop);
}

} // namespace cx::tensor
