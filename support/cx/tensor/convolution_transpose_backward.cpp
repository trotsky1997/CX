// SPDX-License-Identifier: Apache-2.0
#include "convolution_transpose_backward.hpp"
#include "cpu_detail.hpp"
#include <cstring>

namespace cx::tensor {
namespace {

// Layouts and their storage bounds are validated before these accesses.
// memcpy also supports valid views whose elements are unaligned.
std::size_t offset4(const Layout& l, std::size_t a, std::size_t b,
                    std::size_t c, std::size_t d) {
    return l.offset + a*l.strides[0] + b*l.strides[1]
                    + c*l.strides[2] + d*l.strides[3];
}

float load4(const TensorView& v, std::size_t a, std::size_t b,
            std::size_t c, std::size_t d) {
    float value;
    std::memcpy(&value, v.storage.data() + offset4(v.layout, a, b, c, d),
                sizeof(value));
    return value;
}

void add_at(const MutableTensorView& v, std::size_t offset, float value) {
    auto* p = v.storage.data() + offset;
    float current;
    std::memcpy(&current, p, sizeof(current));
    current += value;
    std::memcpy(p, &current, sizeof(current));
}

void add4(const MutableTensorView& v, std::size_t a, std::size_t b,
          std::size_t c, std::size_t d, float value) {
    add_at(v, offset4(v.layout, a, b, c, d), value);
}

void clear_tensor(const MutableTensorView& v) {
    if (!v.storage.empty()) std::memset(v.storage.data(), 0, v.storage.size());
}

// The forward shape calculation checks the full uncropped extent for
// overflow. For nonempty input axes, the sum below is therefore representable.
bool output_coordinate(std::size_t i, std::size_t k, std::size_t stride,
                       std::size_t dilation, std::size_t padding,
                       std::size_t extent, std::size_t& position) {
    const auto p = i*stride + k*dilation;
    if (p < padding || p - padding >= extent) return false;
    position = p - padding;
    return true;
}

} // namespace

Result<ConvTranspose2DGradients> conv_transpose2d_backward(
    TensorView input, TensorView weights, TensorView output_gradient,
    const ConvTranspose2DOptions& o, bool compute_bias, std::stop_token stop) {
    return detail::guard([&]() -> Result<ConvTranspose2DGradients> {
        auto cancelled = []() {
            return detail::fail(ErrorCode::cancelled, "Transposed convolution backward cancelled");
        };
        if (stop.stop_requested()) return cancelled();
        auto status = detail::f32_view(input);
        if (!status) return std::unexpected(status.error());
        status = detail::f32_view(weights);
        if (!status) return std::unexpected(status.error());
        status = detail::f32_view(output_gradient);
        if (!status) return std::unexpected(status.error());
        auto shape = conv_transpose2d_shape(input.shape(), weights.shape(), o);
        if (!shape) return std::unexpected(shape.error());
        if (output_gradient.shape() != *shape)
            return detail::fail(ErrorCode::incompatible_shape,
                                "Output gradient must match transposed convolution output shape");

        auto dx = Tensor::allocate(DType::f32, input.shape(), o.max_bytes);
        if (!dx) return std::unexpected(dx.error());
        auto dw = Tensor::allocate(DType::f32, weights.shape(), o.max_bytes);
        if (!dw) return std::unexpected(dw.error());
        std::optional<Tensor> db;
        if (compute_bias) {
            auto bias = Tensor::allocate(DType::f32, Shape{(*shape)[1]}, o.max_bytes);
            if (!bias) return std::unexpected(bias.error());
            db.emplace(std::move(*bias));
        }
        auto vx = dx->view();
        auto vw = dw->view();
        clear_tensor(vx);
        clear_tensor(vw);
        if (db) clear_tensor(db->view());

        // Empty outputs have zero derivatives, including for nonempty weights.
        if ((*shape)[0] && (*shape)[2] && (*shape)[3]) {
            if (db) {
                auto vb = db->view();
                for (std::size_t n = 0; n < (*shape)[0]; ++n)
                for (std::size_t c = 0; c < (*shape)[1]; ++c)
                for (std::size_t y = 0; y < (*shape)[2]; ++y) {
                    if (stop.stop_requested()) return cancelled();
                    for (std::size_t x = 0; x < (*shape)[3]; ++x)
                        add_at(vb, vb.layout.offset + c*vb.layout.strides[0],
                               load4(output_gradient, n, c, y, x));
                }
            }

            const auto& s = input.shape();
            const auto& k = weights.shape();
            const auto inputs_per_group = s[1] / o.groups;
            for (std::size_t n = 0; n < s[0]; ++n)
            for (std::size_t ic = 0; ic < s[1]; ++ic) {
                const auto first_output = (ic / inputs_per_group) * k[1];
                for (std::size_t iy = 0; iy < s[2]; ++iy) {
                    if (stop.stop_requested()) return cancelled();
                    for (std::size_t ix = 0; ix < s[3]; ++ix) {
                        const float value = load4(input, n, ic, iy, ix);
                        for (std::size_t ky = 0; ky < k[2]; ++ky) {
                            std::size_t oy;
                            if (!output_coordinate(iy, ky, o.stride.h, o.dilation.h,
                                                   o.padding.top, (*shape)[2], oy)) continue;
                            for (std::size_t kx = 0; kx < k[3]; ++kx) {
                                std::size_t ox;
                                if (!output_coordinate(ix, kx, o.stride.w, o.dilation.w,
                                                       o.padding.left, (*shape)[3], ox)) continue;
                                for (std::size_t oc = 0; oc < k[1]; ++oc) {
                                    const float g = load4(output_gradient, n, first_output + oc, oy, ox);
                                    add4(vx, n, ic, iy, ix, g * load4(weights, ic, oc, ky, kx));
                                    add4(vw, ic, oc, ky, kx, g * value);
                                }
                            }
                        }
                    }
                }
            }
        }
        if (stop.stop_requested()) return cancelled();
        return ConvTranspose2DGradients{std::move(*dx), std::move(*dw), std::move(db)};
    });
}

} // namespace cx::tensor
