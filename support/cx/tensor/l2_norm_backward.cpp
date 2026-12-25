// SPDX-License-Identifier: Apache-2.0
#include "l2_norm_backward.hpp"
#include "cpu_detail.hpp"
#include <cmath>
#include <limits>
#include <utility>

namespace cx::tensor {
namespace {

struct SliceNorm {
    double norm;
    bool has_nan;
};

Result<std::size_t> resolve_axis(const Shape& shape, std::ptrdiff_t axis) {
    const auto rank = static_cast<std::ptrdiff_t>(shape.size());
    if (rank == 0) {
        return detail::fail(ErrorCode::invalid_axis,
                            "Scalar tensor has no valid norm axis");
    }
    const std::ptrdiff_t normalized = axis < 0 ? axis + rank : axis;
    if (normalized < 0 || normalized >= rank) {
        return detail::fail(ErrorCode::invalid_axis,
                            "Norm axis is outside the tensor rank");
    }
    return static_cast<std::size_t>(normalized);
}

Shape reduced_shape(const Shape& shape, std::size_t axis, bool keep_dims) {
    Shape result = shape;
    if (keep_dims) {
        result[axis] = 1;
    } else {
        result.erase(result.begin() + static_cast<std::ptrdiff_t>(axis));
    }
    return result;
}

Shape input_coordinate(const Shape& input_shape,
                       std::size_t axis,
                       bool keep_dims,
                       const Shape& outer,
                       std::size_t coordinate) {
    if (keep_dims) {
        Shape index = outer;
        index[axis] = coordinate;
        return index;
    }
    return detail::axis_index(input_shape, axis, outer, coordinate);
}

Result<SliceNorm> compute_slice_norm(TensorView input,
                                     std::size_t axis,
                                     bool keep_dims,
                                     const Shape& outer,
                                     std::size_t width, std::stop_token stop) {
    double sum_sq = 0.0;
    bool has_nan = false;
    for (std::size_t k = 0; k < width; ++k) {
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "L2 norm cancelled");
        const Shape index =
            input_coordinate(input.layout.shape, axis, keep_dims, outer, k);
        auto value = read_f32(input, index);
        if (!value) {
            return std::unexpected(value.error());
        }
        if (std::isnan(*value)) {
            has_nan = true;
        } else {
            const double element = static_cast<double>(*value);
            sum_sq += element * element;
        }
    }
    return SliceNorm{std::sqrt(sum_sq), has_nan};
}

} // namespace

Result<Tensor> l2_norm(TensorView input,
                       std::ptrdiff_t axis,
                       bool keep_dims) {
    return l2_norm(input, axis, keep_dims, {});
}

Result<Tensor> l2_norm(TensorView input, std::ptrdiff_t axis, bool keep_dims,
                       std::stop_token stop) {
    return detail::guard([&]() -> Result<Tensor> {
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "L2 norm cancelled");
        if (auto status = detail::f32_view(input); !status) {
            return std::unexpected(status.error());
        }
        const auto& shape = input.layout.shape;
        auto resolved_axis = resolve_axis(shape, axis);
        if (!resolved_axis) {
            return std::unexpected(resolved_axis.error());
        }
        const Shape output_shape =
            reduced_shape(shape, *resolved_axis, keep_dims);
        auto output = Tensor::allocate(DType::f32, output_shape);
        if (!output) {
            return std::unexpected(output.error());
        }
        auto count = elements(output_shape);
        if (!count) {
            return std::unexpected(count.error());
        }
        const std::size_t width = shape[*resolved_axis];
        auto destination = output->view();
        for (std::size_t linear = 0; linear < *count; ++linear) {
            if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "L2 norm cancelled");
            const Shape out = index_from_linear(output_shape, linear);
            auto slice = compute_slice_norm(
                input, *resolved_axis, keep_dims, out, width, stop);
            if (!slice) {
                return std::unexpected(slice.error());
            }
            const float norm = slice->has_nan
                                   ? std::numeric_limits<float>::quiet_NaN()
                                   : static_cast<float>(slice->norm);
            if (auto status = write_f32(destination, out, norm); !status) {
                return std::unexpected(status.error());
            }
        }
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "L2 norm cancelled");
        return std::move(*output);
    });
}

Result<Tensor> l2_norm_backward(TensorView input,
                                TensorView output_gradient,
                                std::ptrdiff_t axis,
                                bool keep_dims,
                                double epsilon) {
    return l2_norm_backward(input, output_gradient, axis, keep_dims, epsilon, {});
}

Result<Tensor> l2_norm_backward(TensorView input, TensorView output_gradient,
                                std::ptrdiff_t axis, bool keep_dims, double epsilon,
                                std::stop_token stop) {
    return detail::guard([&]() -> Result<Tensor> {
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "L2 norm cancelled");
        if (auto status = detail::f32_view(input); !status) {
            return std::unexpected(status.error());
        }
        if (auto status = detail::f32_view(output_gradient); !status) {
            return std::unexpected(status.error());
        }
        if (!std::isfinite(epsilon) || epsilon < 0.0) {
            return detail::fail(ErrorCode::unsupported,
                                "Epsilon must be finite and nonnegative");
        }
        const auto& shape = input.layout.shape;
        auto resolved_axis = resolve_axis(shape, axis);
        if (!resolved_axis) {
            return std::unexpected(resolved_axis.error());
        }
        const Shape expected_grad_shape =
            reduced_shape(shape, *resolved_axis, keep_dims);
        if (output_gradient.layout.shape != expected_grad_shape) {
            return detail::fail(
                ErrorCode::invalid_shape,
                "Output gradient shape does not match reduced input shape");
        }
        auto output = Tensor::allocate(DType::f32, shape);
        if (!output) {
            return std::unexpected(output.error());
        }
        auto grad_count = elements(expected_grad_shape);
        if (!grad_count) {
            return std::unexpected(grad_count.error());
        }
        const std::size_t width = shape[*resolved_axis];
        auto destination = output->view();
        for (std::size_t linear = 0; linear < *grad_count; ++linear) {
            if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "L2 norm cancelled");
            const Shape out = index_from_linear(expected_grad_shape, linear);
            auto grad_value = read_f32(output_gradient, out);
            if (!grad_value) {
                return std::unexpected(grad_value.error());
            }
            auto slice = compute_slice_norm(
                input, *resolved_axis, keep_dims, out, width, stop);
            if (!slice) {
                return std::unexpected(slice.error());
            }
            const bool emit_nan = slice->has_nan || std::isnan(*grad_value);
            const bool zero_derivative = !emit_nan && slice->norm <= epsilon;
            for (std::size_t k = 0; k < width; ++k) {
                if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "L2 norm cancelled");
                const Shape index =
                    input_coordinate(shape, *resolved_axis, keep_dims, out, k);
                float dx = 0.0f;
                if (emit_nan) {
                    dx = std::numeric_limits<float>::quiet_NaN();
                } else if (!zero_derivative) {
                    auto x = read_f32(input, index);
                    if (!x) {
                        return std::unexpected(x.error());
                    }
                    const double unit = static_cast<double>(*x) / slice->norm;
                    dx = static_cast<float>(static_cast<double>(*grad_value) *
                                            unit);
                }
                if (auto status = write_f32(destination, index, dx); !status) {
                    return std::unexpected(status.error());
                }
            }
        }
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "L2 norm cancelled");
        return std::move(*output);
    });
}

} // namespace cx::tensor
