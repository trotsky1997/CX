// SPDX-License-Identifier: Apache-2.0
#include "convolution_backward.hpp"
#include "cpu_detail.hpp"
#include <array>
#include <initializer_list>
#include <cmath>
#include <limits>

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
// Invert the checked convolution coordinate for a fixed input.
bool output_coordinate(std::size_t input,std::size_t kernel,std::size_t stride,
                       std::size_t dilation,std::size_t padding,std::size_t extent,std::size_t& output) {
    const auto padded=input+padding, spread=kernel*dilation;
    if(padded<spread)return false;
    const auto delta=padded-spread;
    if(delta%stride)return false;
    output=delta/stride;
    return output<extent;
}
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
        auto dx = Tensor::zeros(DType::f32, input.shape());
        if (!dx) return std::unexpected(dx.error());
        auto dw = Tensor::zeros(DType::f32, weights.shape());
        if (!dw) return std::unexpected(dw.error());
        std::optional<Tensor> db;
        if (compute_bias) {
            auto bias = Tensor::allocate(DType::f32, {weights.shape()[0]});
            if (!bias) return std::unexpected(bias.error());
            db.emplace(std::move(*bias));
        }
        if (db) {
            for (std::size_t oc = 0; oc < (*output_shape)[1]; ++oc) {
                Sum sum;
                for (std::size_t n = 0; n < (*output_shape)[0]; ++n)
                for (std::size_t y = 0; y < (*output_shape)[2]; ++y)
                for (std::size_t x = 0; x < (*output_shape)[3]; ++x) {
                    if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Convolution differentiation cancelled");
                    auto g = read_f32(gradient, std::array{n,oc,y,x});
                    if (!g) return std::unexpected(g.error());
                    sum.add(*g);
                }
                if (!std::isfinite(sum.result()) || std::abs(sum.result()) > std::numeric_limits<float>::max())
                    return detail::fail(ErrorCode::overflow, "Convolution bias gradient exceeds finite F32");
                auto written = write_f32(db->view(), std::array{oc}, static_cast<float>(sum.result()));
                if (!written) return std::unexpected(written.error());
            }
        }
        auto dx_view = dx->view(), dw_view = dw->view();
        const auto& shape = input.shape();
        const auto& kernel = weights.shape();
        const auto outputs_per_group = kernel[0] / options.groups;
        if((*output_shape)[0]&&(*output_shape)[2]&&(*output_shape)[3]) {
            for(std::size_t n=0;n<shape[0];++n)
            for(std::size_t ic=0;ic<shape[1];++ic) {
                const auto first_output=(ic/kernel[1])*outputs_per_group;
                const auto local_ic=ic%kernel[1];
                for(std::size_t iy=0;iy<shape[2];++iy)
                for(std::size_t ix=0;ix<shape[3];++ix) {
                    if(stop.stop_requested())return detail::fail(ErrorCode::cancelled,"Convolution differentiation cancelled");
                    Sum sum;
                    for(std::size_t oc=first_output;oc<first_output+outputs_per_group;++oc)
                    for(std::size_t ky=kernel[2];ky-- >0;) {
                        std::size_t oy;
                        if(!output_coordinate(iy,ky,options.stride.h,options.dilation.h,options.padding.top,(*output_shape)[2],oy))continue;
                        for(std::size_t kx=kernel[3];kx-- >0;) {
                            std::size_t ox;
                            if(!output_coordinate(ix,kx,options.stride.w,options.dilation.w,options.padding.left,(*output_shape)[3],ox))continue;
                            auto g=read_f32(gradient,std::array{n,oc,oy,ox});
                            auto w=read_f32(weights,std::array{oc,local_ic,ky,kx});
                            if(!g)return std::unexpected(g.error());
                            if(!w)return std::unexpected(w.error());
                            sum.add(static_cast<double>(*g)* *w);
                        }
                    }
                    auto written=write_f32(dx_view,std::array{n,ic,iy,ix},static_cast<float>(sum.result()));
                    if(!written)return std::unexpected(written.error());
                }
            }
            for(std::size_t oc=0;oc<kernel[0];++oc) {
                const auto first_channel=(oc/outputs_per_group)*kernel[1];
                for(std::size_t ic=0;ic<kernel[1];++ic)
                for(std::size_t ky=0;ky<kernel[2];++ky)
                for(std::size_t kx=0;kx<kernel[3];++kx) {
                    if(stop.stop_requested())return detail::fail(ErrorCode::cancelled,"Convolution differentiation cancelled");
                    Sum sum;
                    for(std::size_t n=0;n<(*output_shape)[0];++n)
                    for(std::size_t y=0;y<(*output_shape)[2];++y) {
                        if(stop.stop_requested())return detail::fail(ErrorCode::cancelled,"Convolution differentiation cancelled");
                        std::size_t iy;
                        if(!coordinate(y,ky,options.stride.h,options.dilation.h,options.padding.top,shape[2],iy))continue;
                        for(std::size_t x=0;x<(*output_shape)[3];++x) {
                            std::size_t ix;
                            if(!coordinate(x,kx,options.stride.w,options.dilation.w,options.padding.left,shape[3],ix))continue;
                            auto g=read_f32(gradient,std::array{n,oc,y,x});
                            auto a=read_f32(input,std::array{n,first_channel+ic,iy,ix});
                            if(!g)return std::unexpected(g.error());
                            if(!a)return std::unexpected(a.error());
                            sum.add(static_cast<double>(*g)* *a);
                        }
                    }
                    auto written=write_f32(dw_view,std::array{oc,ic,ky,kx},static_cast<float>(sum.result()));
                    if(!written)return std::unexpected(written.error());
                }
            }
        }
        if(stop.stop_requested())return detail::fail(ErrorCode::cancelled,"Convolution differentiation cancelled");
        return Conv2DGradients{std::move(*dx), std::move(*dw), std::move(db)};
    });
}

} // namespace cx::tensor
