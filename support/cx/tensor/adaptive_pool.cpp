// SPDX-License-Identifier: Apache-2.0
#include "adaptive_pool.hpp"
#include "cpu_detail.hpp"

#include <algorithm>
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
        else correction=0;
        value=next;
    }
    double result()const{return value+correction;}
};

Error make_error(ErrorCode code, const char* message) {
    return Error{code, message};
}

// Computes floor(a*b/divisor), reporting overflow instead of wrapping.
Result<std::size_t> floor_product_ratio(std::size_t a, std::size_t b,
                                        std::size_t divisor) {
    if (divisor == 0) {
        return std::unexpected(make_error(ErrorCode::invalid_shape,
                                          "adaptive pooling output dimension is zero"));
    }
    if (a != 0 && b > std::numeric_limits<std::size_t>::max() / a) {
        return std::unexpected(make_error(ErrorCode::overflow,
                                          "adaptive pooling window calculation overflow"));
    }
    return (a * b) / divisor;
}

Result<std::size_t> ceil_product_ratio(std::size_t a, std::size_t b,
                                       std::size_t divisor) {
    auto product = floor_product_ratio(a, b, divisor);
    if (!product) return std::unexpected(product.error());
    // Avoid adding divisor-1 to the product, which could itself overflow.
    const std::size_t remainder = (a * b) % divisor;
    return *product + (remainder != 0 ? 1u : 0u);
}

Result<void> validate_input(TensorView input, std::size_t output_height,
                            std::size_t output_width) {
    if (input.shape().size() != 4) {
        return std::unexpected(make_error(ErrorCode::invalid_shape,
                                          "adaptive pooling requires an NCHW rank-4 tensor"));
    }
    if (input.dtype() != DType::f32) {
        return std::unexpected(make_error(ErrorCode::dtype,
                                          "CPU adaptive pooling supports f32 tensors only"));
    }
    if (output_height == 0 || output_width == 0) {
        return std::unexpected(make_error(ErrorCode::invalid_shape,
                                          "adaptive pooling output dimensions must be positive"));
    }
    if (input.shape()[2] == 0 || input.shape()[3] == 0) {
        return std::unexpected(make_error(ErrorCode::invalid_shape,
                                          "adaptive pooling requires nonempty spatial dimensions"));
    }
    return {};
}

Result<std::pair<std::size_t, std::size_t>> window_bounds(
    std::size_t output_index, std::size_t input_size, std::size_t output_size) {
    auto first = floor_product_ratio(output_index, input_size, output_size);
    if (!first) return std::unexpected(first.error());
    auto last = ceil_product_ratio(output_index + 1, input_size, output_size);
    if (!last) return std::unexpected(last.error());
    if (*first >= *last || *last > input_size) {
        return std::unexpected(make_error(ErrorCode::invalid_shape,
                                          "adaptive pooling produced an empty window"));
    }
    return std::pair{*first, *last};
}

} // namespace

Result<Shape> adaptive_pool2d_shape(const Shape& input,
                                    std::size_t output_height,
                                    std::size_t output_width) {
    if (input.size() != 4) {
        return std::unexpected(make_error(ErrorCode::invalid_shape,
                                          "adaptive pooling requires an NCHW rank-4 tensor"));
    }
    if (output_height == 0 || output_width == 0 || input[2] == 0 || input[3] == 0) {
        return std::unexpected(make_error(ErrorCode::invalid_shape,
                                          "adaptive pooling dimensions must be positive"));
    }
    // Check every window calculation here so shape queries report the same
    // overflow conditions as the operators.
    for (std::size_t i = 0; i < output_height; ++i) {
        auto bounds = window_bounds(i, input[2], output_height);
        if (!bounds) return std::unexpected(bounds.error());
    }
    for (std::size_t i = 0; i < output_width; ++i) {
        auto bounds = window_bounds(i, input[3], output_width);
        if (!bounds) return std::unexpected(bounds.error());
    }
    return Shape{input[0], input[1], output_height, output_width};
}

Result<Tensor> max_adaptive_pool2d(TensorView input,
                                   std::size_t output_height,
                                   std::size_t output_width) {
    auto valid = validate_input(input, output_height, output_width);
    if (!valid) return std::unexpected(valid.error());
    auto shape = adaptive_pool2d_shape(input.shape(), output_height, output_width);
    if (!shape) return std::unexpected(shape.error());
    auto output = Tensor::allocate(DType::f32, std::move(*shape));
    if (!output) return std::unexpected(output.error());

    const auto n_size = input.shape()[0];
    const auto c_size = input.shape()[1];
    const auto in_h = input.shape()[2];
    const auto in_w = input.shape()[3];
    for (std::size_t n = 0; n < n_size; ++n) {
        for (std::size_t c = 0; c < c_size; ++c) {
            for (std::size_t oh = 0; oh < output_height; ++oh) {
                auto h_bounds = window_bounds(oh, in_h, output_height);
                if (!h_bounds) return std::unexpected(h_bounds.error());
                for (std::size_t ow = 0; ow < output_width; ++ow) {
                    auto w_bounds = window_bounds(ow, in_w, output_width);
                    if (!w_bounds) return std::unexpected(w_bounds.error());
                    float maximum = 0.0f;
                    bool have_value = false;
                    bool has_nan = false;
                    for (std::size_t ih = h_bounds->first; ih < h_bounds->second; ++ih) {
                        for (std::size_t iw = w_bounds->first; iw < w_bounds->second; ++iw) {
                            const std::size_t index[] = {n, c, ih, iw};
                            auto value = read_f32(input, index);
                            if (!value) return std::unexpected(value.error());
                            if (*value != *value) {
                                has_nan = true;
                                break;
                            }
                            if (!have_value || *value > maximum) maximum = *value;
                            have_value = true;
                        }
                        if (has_nan) break;
                    }
                    if (has_nan) maximum = std::numeric_limits<float>::quiet_NaN();
                    if (!have_value && !has_nan) {
                        return std::unexpected(make_error(ErrorCode::invalid_shape,
                                                          "adaptive max pooling encountered an empty window"));
                    }
                    const std::size_t out_index[] = {n, c, oh, ow};
                    auto written = write_f32(output->view(), out_index, maximum);
                    if (!written) return std::unexpected(written.error());
                }
            }
        }
    }
    return std::move(*output);
}

Result<Tensor> average_adaptive_pool2d(TensorView input,
                                       std::size_t output_height,
                                       std::size_t output_width) {
    auto valid = validate_input(input, output_height, output_width);
    if (!valid) return std::unexpected(valid.error());
    auto shape = adaptive_pool2d_shape(input.shape(), output_height, output_width);
    if (!shape) return std::unexpected(shape.error());
    auto output = Tensor::allocate(DType::f32, std::move(*shape));
    if (!output) return std::unexpected(output.error());

    const auto n_size = input.shape()[0];
    const auto c_size = input.shape()[1];
    const auto in_h = input.shape()[2];
    const auto in_w = input.shape()[3];
    for (std::size_t n = 0; n < n_size; ++n) {
        for (std::size_t c = 0; c < c_size; ++c) {
            for (std::size_t oh = 0; oh < output_height; ++oh) {
                auto h_bounds = window_bounds(oh, in_h, output_height);
                if (!h_bounds) return std::unexpected(h_bounds.error());
                for (std::size_t ow = 0; ow < output_width; ++ow) {
                    auto w_bounds = window_bounds(ow, in_w, output_width);
                    if (!w_bounds) return std::unexpected(w_bounds.error());
                    Sum sum;
                    std::size_t count = 0;
                    for (std::size_t ih = h_bounds->first; ih < h_bounds->second; ++ih) {
                        for (std::size_t iw = w_bounds->first; iw < w_bounds->second; ++iw) {
                            const std::size_t index[] = {n, c, ih, iw};
                            auto value = read_f32(input, index);
                            if (!value) return std::unexpected(value.error());
                            sum.add(*value);
                            ++count;
                        }
                    }
                    if (count == 0) {
                        return std::unexpected(make_error(ErrorCode::invalid_shape,
                                                          "adaptive average pooling encountered an empty window"));
                    }
                    const std::size_t out_index[] = {n, c, oh, ow};
                    auto written = write_f32(output->view(), out_index,
                                             static_cast<float>(sum.result() / static_cast<double>(count)));
                    if (!written) return std::unexpected(written.error());
                }
            }
        }
    }
    return std::move(*output);
}

namespace {
Result<Tensor> adaptive_pool2d_backward(TensorView input,
    TensorView output_gradient, std::size_t output_height,
    std::size_t output_width, bool maximum, std::stop_token stop) {
    return detail::guard([&]() -> Result<Tensor> {
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Adaptive pooling differentiation cancelled");
        auto valid = validate_input(input, output_height, output_width);
        if (!valid) return std::unexpected(valid.error());
        if (auto status = detail::f32_view(input); !status) return std::unexpected(status.error());
        if (auto status = detail::f32_view(output_gradient); !status) return std::unexpected(status.error());
        auto shape = adaptive_pool2d_shape(input.shape(), output_height, output_width);
        if (!shape) return std::unexpected(shape.error());
        if (output_gradient.shape() != *shape)
            return detail::fail(ErrorCode::incompatible_shape, "Adaptive pooling output gradient shape differs");
        auto result = Tensor::zeros(DType::f32, input.shape());
        if (!result) return std::unexpected(result.error());
        auto count = elements(input.shape());
        if (!count) return std::unexpected(count.error());
        if(*count>default_max_bytes/sizeof(Sum))
            return detail::fail(ErrorCode::allocation,"Adaptive pooling gradient workspace exceeds byte budget");
        std::vector<Sum> sums(*count);
        for (std::size_t n = 0; n < (*shape)[0]; ++n)
        for (std::size_t c = 0; c < (*shape)[1]; ++c)
        for (std::size_t h = 0; h < output_height; ++h) {
            auto hb = window_bounds(h, input.shape()[2], output_height);
            if (!hb) return std::unexpected(hb.error());
            for (std::size_t w = 0; w < output_width; ++w) {
                if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Adaptive pooling differentiation cancelled");
                auto wb = window_bounds(w, input.shape()[3], output_width);
                if (!wb) return std::unexpected(wb.error());
                const double divisor = static_cast<double>(hb->second - hb->first) *
                    static_cast<double>(wb->second - wb->first);
                auto seed = read_f32(output_gradient, Shape{n,c,h,w});
                if (!seed) return std::unexpected(seed.error());
                const double contribution = static_cast<double>(*seed) / divisor;
                std::size_t winner = 0;
                float best = 0;
                bool have_winner = false;
                for (std::size_t y = hb->first; y < hb->second; ++y) {
                    if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Adaptive pooling differentiation cancelled");
                    for (std::size_t x = wb->first; x < wb->second; ++x) {
                        const Shape position{n,c,y,x};
                        const auto target = detail::linear_index(input.shape(), position);
                        if (!maximum) {
                            sums[target].add(contribution);
                            continue;
                        }
                        auto value = read_f32(input, position);
                        if (!value) return std::unexpected(value.error());
                        if (std::isnan(*value))
                            return detail::fail(ErrorCode::unsupported, "Adaptive max pooling derivative is unavailable for a window containing NaN");
                        if (!have_winner || *value > best) {
                            winner = target;
                            best = *value;
                            have_winner = true;
                        }
                    }
                }
                if (maximum) {
                    if (!have_winner) return detail::fail(ErrorCode::invalid_shape, "Adaptive max pooling encountered an empty window");
                    sums[winner].add(static_cast<double>(*seed));
                }
            }
        }
        for (std::size_t k = 0; k < sums.size(); ++k) {
            if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Adaptive pooling differentiation cancelled");
            auto status = detail::linear(result->view(), k, static_cast<float>(sums[k].result()));
            if (!status) return std::unexpected(status.error());
        }
        return std::move(*result);
    });
}

} // namespace

Result<Tensor> average_adaptive_pool2d_backward(TensorView input,
    TensorView output_gradient, std::size_t output_height,
    std::size_t output_width, std::stop_token stop) {
    return adaptive_pool2d_backward(input, output_gradient, output_height, output_width, false, stop);
}
Result<Tensor> max_adaptive_pool2d_backward(TensorView input,
    TensorView output_gradient, std::size_t output_height,
    std::size_t output_width, std::stop_token stop) {
    return adaptive_pool2d_backward(input, output_gradient, output_height, output_width, true, stop);
}

} // namespace cx::tensor
