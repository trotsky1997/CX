// SPDX-License-Identifier: Apache-2.0
#include "adaptive_pool.hpp"

#include <algorithm>
#include <limits>

namespace cx::tensor {
namespace {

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
                    float sum = 0.0f;
                    std::size_t count = 0;
                    for (std::size_t ih = h_bounds->first; ih < h_bounds->second; ++ih) {
                        for (std::size_t iw = w_bounds->first; iw < w_bounds->second; ++iw) {
                            const std::size_t index[] = {n, c, ih, iw};
                            auto value = read_f32(input, index);
                            if (!value) return std::unexpected(value.error());
                            sum += *value;
                            ++count;
                        }
                    }
                    if (count == 0) {
                        return std::unexpected(make_error(ErrorCode::invalid_shape,
                                                          "adaptive average pooling encountered an empty window"));
                    }
                    const std::size_t out_index[] = {n, c, oh, ow};
                    auto written = write_f32(output->view(), out_index,
                                             sum / static_cast<float>(count));
                    if (!written) return std::unexpected(written.error());
                }
            }
        }
    }
    return std::move(*output);
}

} // namespace cx::tensor
