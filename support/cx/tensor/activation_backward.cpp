// SPDX-License-Identifier: Apache-2.0
#include "activation_backward.hpp"
#include "cpu_detail.hpp"
#include <cmath>
#include <limits>

namespace cx::tensor {
namespace {

// Evaluate in double so that finite F32 inputs do not overflow intermediate
// products. Use the exponential tail directly even when sigmoid rounds to one.
double activation_derivative(double x, ActivationOp operation) {
    if (std::isnan(x)) return x;
    if (operation == ActivationOp::relu) return x > 0 ? 1.0 : 0.0;
    if (std::isinf(x)) {
        if (operation == ActivationOp::silu || operation == ActivationOp::gelu)
            return x > 0 ? 1.0 : 0.0;
        return 0.0;
    }
    if (operation == ActivationOp::tanh) {
        const double e = std::exp(-2.0 * std::abs(x));
        const double denominator = 1.0 + e;
        return 4.0 * e / (denominator * denominator);
    }
    if (operation == ActivationOp::gelu) {
        constexpr double inv_sqrt_two = 0.70710678118654752440;
        constexpr double inv_sqrt_two_pi = 0.39894228040143267794;
        return 0.5 * std::erfc(-x * inv_sqrt_two) +
               x * std::exp(-0.5 * x * x) * inv_sqrt_two_pi;
    }
    const double e = std::exp(-std::abs(x));
    const double denominator = 1.0 + e;
    const double sigmoid = x >= 0 ? 1.0 / denominator : e / denominator;
    const double sigmoid_prime = e / (denominator * denominator);
    if (operation == ActivationOp::sigmoid) return sigmoid_prime;
    return sigmoid + x * sigmoid_prime;
}

} // namespace

Result<Tensor> activation_backward(TensorView input,
                                    TensorView output_gradient,
                                    ActivationOp operation,
                                    std::size_t max_bytes,
                                    std::stop_token stop) {
    return detail::guard([&]() -> Result<Tensor> {
        if (auto r = detail::f32_view(input); !r) return std::unexpected(r.error());
        if (auto r = detail::f32_view(output_gradient); !r) return std::unexpected(r.error());
        if (input.layout.shape != output_gradient.layout.shape)
            return detail::fail(ErrorCode::invalid_shape, "Activation gradient shape must match input shape");
        switch (operation) {
        case ActivationOp::sigmoid:
        case ActivationOp::silu:
        case ActivationOp::gelu:
        case ActivationOp::tanh:
        case ActivationOp::relu:
            break;
        default:
            return detail::fail(ErrorCode::unsupported, "Unknown activation");
        }
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Activation backward cancelled");
        auto count = elements(input.layout.shape);
        if (!count) return std::unexpected(count.error());
        auto output = Tensor::allocate(DType::f32, input.layout.shape, max_bytes);
        if (!output) return std::unexpected(output.error());
        auto destination = output->view();
        for (std::size_t i = 0; i < *count; ++i) {
            if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Activation backward cancelled");
            const auto index = index_from_linear(input.layout.shape, i);
            auto x = read_f32(input, index);
            if (!x) return std::unexpected(x.error());
            auto dy = read_f32(output_gradient, index);
            if (!dy) return std::unexpected(dy.error());
            const double derivative = activation_derivative(*x, operation);
            const double dx = operation == ActivationOp::relu && derivative == 0 && !std::isnan(*dy)
                ? 0.0 : static_cast<double>(*dy) * derivative;
            auto written = write_f32(destination, index, static_cast<float>(dx));
            if (!written) return std::unexpected(written.error());
        }
        return std::move(*output);
    });
}

} // namespace cx::tensor
