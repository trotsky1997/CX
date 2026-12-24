// SPDX-License-Identifier: Apache-2.0
#include "resize2d.hpp"
#include "cpu_detail.hpp"
#include <algorithm>
#include <cmath>

namespace cx::tensor {
namespace {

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

double interpolate(double a, double b, double fraction) {
    // Avoid reading an unused neighbor into the arithmetic at exact borders.
    if (fraction == 0.0) return a;
    if (fraction == 1.0) return b;
    return (1.0 - fraction) * a + fraction * b;
}

} // namespace

Result<Shape> resize2d_shape(const Shape& input, const Resize2dOptions& options) {
    return detail::guard([&]() -> Result<Shape> {
        if (input.size() != 4)
            return detail::fail(ErrorCode::invalid_shape, "Resize requires NCHW rank 4");
        if (input[2] == 0 || input[3] == 0 || options.output_h == 0 || options.output_w == 0)
            return detail::fail(ErrorCode::invalid_shape, "Resize spatial dimensions must be positive");
        if (options.coordinates != Resize2dCoordinates::align_corners &&
            options.coordinates != Resize2dCoordinates::half_pixel)
            return detail::fail(ErrorCode::unsupported, "Unsupported resize coordinate mode");
        auto input_count = elements(input);
        if (!input_count) return std::unexpected(input_count.error());
        Shape output{input[0], input[1], options.output_h, options.output_w};
        auto output_count = elements(output);
        if (!output_count) return std::unexpected(output_count.error());
        return output;
    });
}

Result<Tensor> resize2d(TensorView input, const Resize2dOptions& options,
                        Resize2dMethod method, std::size_t max_bytes,
                        std::stop_token stop) {
    return detail::guard([&]() -> Result<Tensor> {
        if (stop.stop_requested())
            return detail::fail(ErrorCode::cancelled, "Resize cancelled");
        if (method != Resize2dMethod::nearest && method != Resize2dMethod::bilinear)
            return detail::fail(ErrorCode::unsupported, "Unsupported resize method");
        auto shape = resize2d_shape(input.shape(), options);
        if (!shape) return std::unexpected(shape.error());
        auto valid = detail::f32_view(input);
        if (!valid) return std::unexpected(valid.error());
        auto output = Tensor::allocate(DType::f32, *shape, max_bytes);
        if (!output) return std::unexpected(output.error());
        auto destination = output->view();
        const auto& dims = input.shape();
        if (dims[0] == 0 || dims[1] == 0) return output;
        Shape source_index(4), target_index(4);
        for (std::size_t n = 0; n < dims[0]; ++n) {
            source_index[0] = target_index[0] = n;
            for (std::size_t c = 0; c < dims[1]; ++c) {
                source_index[1] = target_index[1] = c;
                for (std::size_t y = 0; y < options.output_h; ++y) {
                    if (stop.stop_requested())
                        return detail::fail(ErrorCode::cancelled, "Resize cancelled");
                    target_index[2] = y;
                    const auto sy = sample_axis(y, dims[2], options.output_h, options.coordinates);
                    for (std::size_t x = 0; x < options.output_w; ++x) {
                        if ((x & 1023u) == 0 && stop.stop_requested())
                            return detail::fail(ErrorCode::cancelled, "Resize cancelled");
                        target_index[3] = x;
                        const auto sx = sample_axis(x, dims[3], options.output_w, options.coordinates);
                        float value;
                        if (method == Resize2dMethod::nearest) {
                            source_index[2] = nearest_index(sy);
                            source_index[3] = nearest_index(sx);
                            auto sample = read_f32(input, source_index);
                            if (!sample) return std::unexpected(sample.error());
                            value = *sample;
                        } else {
                            auto fetch = [&](std::size_t row, std::size_t col) -> Result<float> {
                                source_index[2] = row;
                                source_index[3] = col;
                                return read_f32(input, source_index);
                            };
                            auto a = fetch(sy.lo, sx.lo);
                            if (!a) return std::unexpected(a.error());
                            double top = *a;
                            if (sx.fraction != 0.0) {
                                auto b = fetch(sy.lo, sx.hi);
                                if (!b) return std::unexpected(b.error());
                                top = interpolate(top, *b, sx.fraction);
                            }
                            double result = top;
                            if (sy.fraction != 0.0) {
                                auto c_sample = fetch(sy.hi, sx.lo);
                                if (!c_sample) return std::unexpected(c_sample.error());
                                double bottom = *c_sample;
                                if (sx.fraction != 0.0) {
                                    auto d = fetch(sy.hi, sx.hi);
                                    if (!d) return std::unexpected(d.error());
                                    bottom = interpolate(bottom, *d, sx.fraction);
                                }
                                result = interpolate(top, bottom, sy.fraction);
                            }
                            value = static_cast<float>(result);
                        }
                        auto written = write_f32(destination, target_index, value);
                        if (!written) return std::unexpected(written.error());
                    }
                }
            }
        }
        return output;
    });
}

Result<Tensor> resize2d_nearest(TensorView input, const Resize2dOptions& options,
                                std::size_t max_bytes, std::stop_token stop) {
    return resize2d(std::move(input), options, Resize2dMethod::nearest, max_bytes, stop);
}

Result<Tensor> resize2d_bilinear(TensorView input, const Resize2dOptions& options,
                                 std::size_t max_bytes, std::stop_token stop) {
    return resize2d(std::move(input), options, Resize2dMethod::bilinear, max_bytes, stop);
}

} // namespace cx::tensor
