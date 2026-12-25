// SPDX-License-Identifier: Apache-2.0
#include "convolution_transpose_backward.hpp"
#include "cpu_detail.hpp"
#include <cstring>
#include <cmath>
#include <limits>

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

void store4(const MutableTensorView& v,std::size_t a,std::size_t b,
            std::size_t c,std::size_t d,float value) {
    std::memcpy(v.storage.data()+offset4(v.layout,a,b,c,d),&value,sizeof(value));
}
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
                // Per-channel sum in widened precision avoids losing a finite
                // residual or producing intermediate f32 overflow.
                auto vb = db->view();
                for (std::size_t c = 0; c < (*shape)[1]; ++c) {
                    Sum sum;
                    for (std::size_t n = 0; n < (*shape)[0]; ++n)
                    for (std::size_t y = 0; y < (*shape)[2]; ++y) {
                        if (stop.stop_requested()) return cancelled();
                        for (std::size_t x = 0; x < (*shape)[3]; ++x)
                            sum.add(load4(output_gradient, n, c, y, x));
                    }
                    if (!std::isfinite(sum.result()) || std::abs(sum.result()) > std::numeric_limits<float>::max())
                        return detail::fail(ErrorCode::overflow, "Transposed convolution bias gradient exceeds finite f32");
                    auto written = write_f32(vb, Shape{c}, static_cast<float>(sum.result()));
                    if (!written) return std::unexpected(written.error());
                }
            }

            const auto& s = input.shape();
            const auto& k = weights.shape();
            const auto inputs_per_group = s[1] / o.groups;
            // Each dX is local to one input coordinate. Each dW is local to
            // one weight and accumulates over batch/spatial input coordinates.
            // Retain compensated F64 until final narrowing without adding
            // output-sized accumulator arrays or changing per-output budgets.
            for(std::size_t n=0;n<s[0];++n)
            for(std::size_t ic=0;ic<s[1];++ic) {
                const auto first_output=(ic/inputs_per_group)*k[1];
                for(std::size_t iy=0;iy<s[2];++iy) {
                    if(stop.stop_requested())return cancelled();
                    for(std::size_t ix=0;ix<s[3];++ix) {
                        Sum sum;
                        for(std::size_t ky=0;ky<k[2];++ky) {
                            std::size_t oy;
                            if(!output_coordinate(iy,ky,o.stride.h,o.dilation.h,o.padding.top,(*shape)[2],oy))continue;
                            for(std::size_t kx=0;kx<k[3];++kx) {
                                std::size_t ox;
                                if(!output_coordinate(ix,kx,o.stride.w,o.dilation.w,o.padding.left,(*shape)[3],ox))continue;
                                for(std::size_t oc=0;oc<k[1];++oc)
                                    sum.add(static_cast<double>(load4(output_gradient,n,first_output+oc,oy,ox))*load4(weights,ic,oc,ky,kx));
                            }
                        }
                        store4(vx,n,ic,iy,ix,static_cast<float>(sum.result()));
                    }
                }
            }
            for(std::size_t ic=0;ic<s[1];++ic) {
                const auto first_output=(ic/inputs_per_group)*k[1];
                for(std::size_t oc=0;oc<k[1];++oc)
                for(std::size_t ky=0;ky<k[2];++ky)
                for(std::size_t kx=0;kx<k[3];++kx) {
                    if(stop.stop_requested())return cancelled();
                    Sum sum;
                    for(std::size_t n=0;n<s[0];++n)
                    for(std::size_t iy=0;iy<s[2];++iy) {
                        if(stop.stop_requested())return cancelled();
                        std::size_t oy;
                        if(!output_coordinate(iy,ky,o.stride.h,o.dilation.h,o.padding.top,(*shape)[2],oy))continue;
                        for(std::size_t ix=0;ix<s[3];++ix) {
                            std::size_t ox;
                            if(!output_coordinate(ix,kx,o.stride.w,o.dilation.w,o.padding.left,(*shape)[3],ox))continue;
                            sum.add(static_cast<double>(load4(output_gradient,n,first_output+oc,oy,ox))*load4(input,n,ic,iy,ix));
                        }
                    }
                    store4(vw,ic,oc,ky,kx,static_cast<float>(sum.result()));
                }
            }
        }
        if (stop.stop_requested()) return cancelled();
        return ConvTranspose2DGradients{std::move(*dx), std::move(*dw), std::move(db)};
    });
}

} // namespace cx::tensor
