// SPDX-License-Identifier: Apache-2.0
#include "pool_backward.hpp"
#include "cpu_detail.hpp"
#include <array>
#include <cmath>
#include <vector>

namespace cx::tensor {
namespace {

bool coordinate(std::size_t output, std::size_t kernel, std::size_t stride,
                std::size_t padding, std::size_t extent, std::size_t& index) {
    // Successful pool2d_shape bounds this sum by the checked padded extent.
    const auto padded = output * stride + kernel;
    if (padded < padding || padded - padding >= extent) return false;
    index = padded - padding;
    return true;
}
struct GradientSum {
    double sum=0, correction=0;
    void add(double term) {
        const double next=sum+term;
        if(std::isfinite(sum)&&std::isfinite(term)&&std::isfinite(next))
            correction+=std::abs(sum)>=std::abs(term)?(sum-next)+term:(term-next)+sum;
        else correction=0;
        sum=next;
    }
    float value() const { return static_cast<float>(sum+correction); }
};
std::size_t logical_index(const Shape& shape,const std::array<std::size_t,4>& index) {
    return ((index[0]*shape[1]+index[1])*shape[2]+index[2])*shape[3]+index[3];
}

Result<Tensor> backward(TensorView input, TensorView gradient, const Pool2dOptions& options,
                        bool maximum, std::stop_token stop) {
    return detail::guard([&]() -> Result<Tensor> {
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Pooling differentiation cancelled");
        if (auto status = detail::f32_view(input); !status) return std::unexpected(status.error());
        if (auto status = detail::f32_view(gradient); !status) return std::unexpected(status.error());
        auto shape = pool2d_shape(input.shape(), options);
        if (!shape) return std::unexpected(shape.error());
        if (gradient.shape() != *shape)
            return detail::fail(ErrorCode::incompatible_shape, "Pooling output gradient shape differs");
        auto count=elements(input.shape());if(!count)return std::unexpected(count.error());
        if(*count>default_max_bytes/sizeof(GradientSum))
            return detail::fail(ErrorCode::allocation,"Pooling gradient workspace exceeds byte budget");
        std::vector<GradientSum> sums(*count);
        auto result = Tensor::allocate(DType::f32, input.shape());
        if (!result) return std::unexpected(result.error());
        auto destination = result->view();
        // pool2d_shape also checks this kernel multiplication for overflow.
        const auto kernel_count = options.kernel_h * options.kernel_w;
        for (std::size_t n = 0; n < (*shape)[0]; ++n)
        for (std::size_t c = 0; c < (*shape)[1]; ++c)
        for (std::size_t y = 0; y < (*shape)[2]; ++y)
        for (std::size_t x = 0; x < (*shape)[3]; ++x) {
            if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Pooling differentiation cancelled");
            auto upstream = read_f32(gradient, std::array{n,c,y,x});
            if (!upstream) return std::unexpected(upstream.error());
            std::size_t used = 0;
            std::array<std::size_t,4> winner{};
            float best = 0;
            for (std::size_t ky = 0; ky < options.kernel_h; ++ky) {
                if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Pooling differentiation cancelled");
                std::size_t iy;
                if (!coordinate(y, ky, options.stride_h, options.padding_top, input.shape()[2], iy)) continue;
                for (std::size_t kx = 0; kx < options.kernel_w; ++kx) {
                    if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Pooling differentiation cancelled");
                    std::size_t ix;
                    if (!coordinate(x, kx, options.stride_w, options.padding_left, input.shape()[3], ix)) continue;
                    const std::array index{n,c,iy,ix};
                    if (maximum) {
                        auto sample = read_f32(input, index);
                        if (!sample) return std::unexpected(sample.error());
                        if (std::isnan(*sample)) return detail::fail(ErrorCode::unsupported,
                            "MaxPool2D derivative is unavailable for a window containing NaN");
                        if (used == 0 || *sample > best) { best = *sample; winner = index; }
                    }
                    ++used;
                }
            }
            if (!used) return detail::fail(ErrorCode::invalid_shape, "Pooling gradient window contains no input samples");
            if (maximum) {
                sums[logical_index(input.shape(),winner)].add(*upstream);
                continue;
            }
            const auto divisor = options.count_include_pad.value_or(false) ? kernel_count : used;
            const auto increment = static_cast<double>(*upstream) / static_cast<double>(divisor);
            for (std::size_t ky = 0; ky < options.kernel_h; ++ky) {
                if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Pooling differentiation cancelled");
                std::size_t iy;
                if (!coordinate(y, ky, options.stride_h, options.padding_top, input.shape()[2], iy)) continue;
                for (std::size_t kx = 0; kx < options.kernel_w; ++kx) {
                    if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Pooling differentiation cancelled");
                    std::size_t ix;
                    if (!coordinate(x, kx, options.stride_w, options.padding_left, input.shape()[3], ix)) continue;
                    sums[logical_index(input.shape(),std::array{n,c,iy,ix})].add(increment);
                }
            }
        }
        for(std::size_t i=0;i<*count;++i){
            if(stop.stop_requested())return detail::fail(ErrorCode::cancelled,"Pooling differentiation cancelled");
            auto status=write_f32(destination,index_from_linear(input.shape(),i),sums[i].value());
            if(!status)return std::unexpected(status.error());
        }
        if(stop.stop_requested())return detail::fail(ErrorCode::cancelled,"Pooling differentiation cancelled");
        return std::move(*result);
    });
}
} // namespace

Result<Tensor> max_pool2d_backward(TensorView input, TensorView gradient,
    const Pool2dOptions& options, std::stop_token stop) {
    return backward(input, gradient, options, true, stop);
}
Result<Tensor> average_pool2d_backward(TensorView input, TensorView gradient,
    const Pool2dOptions& options, std::stop_token stop) {
    return backward(input, gradient, options, false, stop);
}
} // namespace cx::tensor
