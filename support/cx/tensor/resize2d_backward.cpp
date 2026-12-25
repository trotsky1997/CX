// SPDX-License-Identifier: Apache-2.0
#include "resize2d_backward.hpp"
#include "cpu_detail.hpp"
#include <utility>
#include <cmath>

namespace cx::tensor {
namespace {

// Match the coordinate calculation and rounding used by resize2d.cpp.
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

// Each axis has monotonically ordered nonzero interpolation support.
// Find exactly the output interval that may contribute to a source index,
// without an output-sized scratch accumulator or a quadratic all-pairs scan.
std::pair<std::size_t,std::size_t> contribution_range(
    std::size_t source,std::size_t input_size,std::size_t output_size,
    Resize2dCoordinates mode,Resize2dMethod method) {
    auto boundary=[&](bool first) {
        std::size_t lo=0,hi=output_size;
        while(lo<hi) {
            const auto mid=lo+(hi-lo)/2;
            const auto sample=sample_axis(mid,input_size,output_size,mode);
            const auto lower=method==Resize2dMethod::nearest?nearest_index(sample):
                (sample.fraction==1.0?sample.hi:sample.lo);
            const auto upper=method==Resize2dMethod::nearest?nearest_index(sample):
                (sample.fraction==0.0?sample.lo:sample.hi);
            if(first?upper<source:lower<=source)lo=mid+1;
            else hi=mid;
        }
        return lo;
    };
    return {boundary(true),boundary(false)};
}
double coefficient(Sample sample,std::size_t source,Resize2dMethod method) {
    if(method==Resize2dMethod::nearest)return nearest_index(sample)==source?1.0:0.0;
    return (sample.lo==source?1.0-sample.fraction:0.0)+
           (sample.hi==source?sample.fraction:0.0);
}

} // namespace

Result<Tensor> resize2d_backward(TensorView input, TensorView output_gradient,
    const Resize2dOptions& options, Resize2dMethod method,
    std::size_t max_bytes, std::stop_token stop) {
    return detail::guard([&]() -> Result<Tensor> {
        if (stop.stop_requested())
            return detail::fail(ErrorCode::cancelled, "Resize backward cancelled");
        if (method != Resize2dMethod::nearest && method != Resize2dMethod::bilinear)
            return detail::fail(ErrorCode::unsupported, "Unsupported resize method");
        auto expected = resize2d_shape(input.shape(), options);
        if (!expected) return std::unexpected(expected.error());
        if (output_gradient.shape() != *expected)
            return detail::fail(ErrorCode::invalid_shape, "Resize gradient shape mismatch");
        auto valid_input = detail::f32_view(input);
        if (!valid_input) return std::unexpected(valid_input.error());
        auto valid_gradient = detail::f32_view(output_gradient);
        if (!valid_gradient) return std::unexpected(valid_gradient.error());
        auto result = Tensor::allocate(DType::f32, input.shape(), max_bytes);
        if (!result) return std::unexpected(result.error());
        auto destination = result->view();
        const auto& dims = input.shape();
        if (dims[0] == 0 || dims[1] == 0) return result;

        for(std::size_t n=0;n<dims[0];++n)
        for(std::size_t c=0;c<dims[1];++c)
        for(std::size_t iy=0;iy<dims[2];++iy) {
            if(stop.stop_requested())return detail::fail(ErrorCode::cancelled,"Resize backward cancelled");
            const auto yr=contribution_range(iy,dims[2],options.output_h,options.coordinates,method);
            for(std::size_t ix=0;ix<dims[3];++ix) {
                if(stop.stop_requested())return detail::fail(ErrorCode::cancelled,"Resize backward cancelled");
                const auto xr=contribution_range(ix,dims[3],options.output_w,options.coordinates,method);
                double sum=0,correction=0;
                for(std::size_t y=yr.first;y<yr.second;++y) {
                    const double wy=coefficient(sample_axis(y,dims[2],options.output_h,options.coordinates),iy,method);
                    if(wy==0)continue;
                    for(std::size_t x=xr.first;x<xr.second;++x) {
                        if((x&1023u)==0&&stop.stop_requested())return detail::fail(ErrorCode::cancelled,"Resize backward cancelled");
                        const double wx=coefficient(sample_axis(x,dims[3],options.output_w,options.coordinates),ix,method);
                        if(wx==0)continue;
                        const auto g=read_f32(output_gradient,Shape{n,c,y,x});
                        if(!g)return std::unexpected(g.error());
                        const double term=static_cast<double>(*g)*wy*wx,next=sum+term;
                        if(std::isfinite(sum)&&std::isfinite(term))
                            correction+=std::abs(sum)>=std::abs(term)?(sum-next)+term:(term-next)+sum;
                        else correction=0;
                        sum=next;
                    }
                }
                auto written=write_f32(destination,Shape{n,c,iy,ix},static_cast<float>(sum+correction));
                if(!written)return std::unexpected(written.error());
            }
        }
        if(stop.stop_requested())return detail::fail(ErrorCode::cancelled,"Resize backward cancelled");
        return result;
    });
}

Result<Tensor> resize2d_nearest_backward(TensorView input, TensorView output_gradient,
    const Resize2dOptions& options, std::size_t max_bytes, std::stop_token stop) {
    return resize2d_backward(std::move(input), std::move(output_gradient), options,
                             Resize2dMethod::nearest, max_bytes, stop);
}

Result<Tensor> resize2d_bilinear_backward(TensorView input, TensorView output_gradient,
    const Resize2dOptions& options, std::size_t max_bytes, std::stop_token stop) {
    return resize2d_backward(std::move(input), std::move(output_gradient), options,
                             Resize2dMethod::bilinear, max_bytes, stop);
}

} // namespace cx::tensor
