// SPDX-License-Identifier: Apache-2.0
#include "convolution_backward.hpp"
#include "cpu_detail.hpp"
#include <array>
#include <initializer_list>

namespace cx::tensor {
namespace {

// conv2d_shape has already bounded these products/sums by the checked padded
// extent. Padding is skipped before subtraction, exactly as in forward conv2d.
bool coordinate(std::size_t output, std::size_t kernel, std::size_t stride,
                std::size_t dilation, std::size_t padding, std::size_t extent, std::size_t& index) {
    const auto padded = output * stride + kernel * dilation;
    if (padded < padding || padded - padding >= extent) return false;
    index = padded - padding;
    return true;
}
Result<void> add_value(MutableTensorView value, std::span<const std::size_t> index, float increment) {
    auto previous = read_f32(value, index);
    if (!previous) return std::unexpected(previous.error());
    return write_f32(value, index, *previous + increment);
}
} // namespace

Result<Conv2DGradients> conv2d_backward(TensorView input, TensorView weights,
    TensorView gradient, const Conv2DOptions& options, bool compute_bias, std::stop_token stop) {
    return detail::guard([&]() -> Result<Conv2DGradients> {
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Convolution differentiation cancelled");
        for (const auto* view : {&input, &weights, &gradient}) {
            if (auto status = detail::f32_view(*view); !status) return std::unexpected(status.error());
        }
        auto output_shape = conv2d_shape(input.shape(), weights.shape(), options);
        if (!output_shape) return std::unexpected(output_shape.error());
        if (gradient.shape() != *output_shape)
            return detail::fail(ErrorCode::incompatible_shape, "Convolution output gradient shape differs");
        auto dx = Tensor::allocate(DType::f32, input.shape());
        if (!dx) return std::unexpected(dx.error());
        auto dw = Tensor::allocate(DType::f32, weights.shape());
        if (!dw) return std::unexpected(dw.error());
        std::optional<Tensor> db;
        if (compute_bias) {
            auto bias = Tensor::allocate(DType::f32, {weights.shape()[0]});
            if (!bias) return std::unexpected(bias.error());
            db.emplace(std::move(*bias));
        }
        auto dx_view = dx->view(), dw_view = dw->view();
        const auto& shape = input.shape();
        const auto& kernel = weights.shape();
        const auto outputs_per_group = kernel[0] / options.groups;
        for (std::size_t n = 0; n < (*output_shape)[0]; ++n)
        for (std::size_t oc = 0; oc < (*output_shape)[1]; ++oc)
        for (std::size_t y = 0; y < (*output_shape)[2]; ++y)
        for (std::size_t x = 0; x < (*output_shape)[3]; ++x) {
            if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Convolution differentiation cancelled");
            auto g = read_f32(gradient, std::array{n, oc, y, x});
            if (!g) return std::unexpected(g.error());
            if (db) {
                auto status = add_value(db->view(), std::array{oc}, *g);
                if (!status) return std::unexpected(status.error());
            }
            const auto first_channel = (oc / outputs_per_group) * kernel[1];
            for (std::size_t ic = 0; ic < kernel[1]; ++ic)
            for (std::size_t ky = 0; ky < kernel[2]; ++ky) {
                if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Convolution differentiation cancelled");
                std::size_t iy;
                if (!coordinate(y, ky, options.stride.h, options.dilation.h, options.padding.top, shape[2], iy)) continue;
                for (std::size_t kx = 0; kx < kernel[3]; ++kx) {
                    std::size_t ix;
                    if (!coordinate(x, kx, options.stride.w, options.dilation.w, options.padding.left, shape[3], ix)) continue;
                    const std::array input_index{n, first_channel + ic, iy, ix};
                    const std::array weight_index{oc, ic, ky, kx};
                    auto a = read_f32(input, input_index), b = read_f32(weights, weight_index);
                    if (!a) return std::unexpected(a.error());
                    if (!b) return std::unexpected(b.error());
                    auto input_status = add_value(dx_view, input_index, *g * *b);
                    if (!input_status) return std::unexpected(input_status.error());
                    auto weight_status = add_value(dw_view, weight_index, *g * *a);
                    if (!weight_status) return std::unexpected(weight_status.error());
                }
            }
        }
        return Conv2DGradients{std::move(*dx), std::move(*dw), std::move(db)};
    });
}

} // namespace cx::tensor
