#include "convolution.hpp"
#include "cpu_detail.hpp"
#include <cmath>
#include <cstring>
#include <limits>

namespace cx::tensor {
namespace {

using detail::fail;
constexpr auto limit = std::numeric_limits<std::size_t>::max();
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

Result<std::size_t> add(std::size_t a, std::size_t b) {
    if (b > limit - a) return fail(ErrorCode::overflow, "Size addition overflow");
    return a + b;
}

Result<std::size_t> mul(std::size_t a, std::size_t b) {
    if (a && b > limit / a) return fail(ErrorCode::overflow, "Size multiplication overflow");
    return a * b;
}

Result<std::size_t> extent(std::size_t input, std::size_t kernel,
                           std::size_t stride, std::size_t dilation,
                           std::size_t before, std::size_t after) {
    if (!kernel || !stride || !dilation)
        return fail(ErrorCode::invalid_shape, "Kernel, stride and dilation must be positive");
    auto spread = mul(kernel - 1, dilation);
    if (!spread) return std::unexpected(spread.error());
    auto effective = add(*spread, 1);
    if (!effective) return std::unexpected(effective.error());
    auto padded = add(input, before);
    if (!padded) return std::unexpected(padded.error());
    padded = add(*padded, after);
    if (!padded) return std::unexpected(padded.error());
    if (*padded < *effective) return std::size_t{0};
    return (*padded - *effective) / stride + 1;
}

Result<Spatial2D> spatial_shape(const Shape& input, Spatial2D kernel,
                                Spatial2D stride, Padding2D padding, Spatial2D dilation) {
    if (input.size() != 4) return fail(ErrorCode::invalid_shape, "Expected NCHW input");
    auto h = extent(input[2], kernel.h, stride.h, dilation.h, padding.top, padding.bottom);
    if (!h) return std::unexpected(h.error());
    auto w = extent(input[3], kernel.w, stride.w, dilation.w, padding.left, padding.right);
    if (!w) return std::unexpected(w.error());
    return Spatial2D{*h, *w};
}

Result<Shape> checked_shape(Shape shape) {
    auto layout = contiguous_layout(DType::f32, shape);
    if (!layout) return std::unexpected(layout.error());
    auto bytes = required_bytes(*layout);
    if (!bytes) return std::unexpected(bytes.error());
    return shape;
}

// These accesses follow successful f32_view checks and use in-range indices.
// required_bytes checks the maximum reachable byte offset. memcpy also supports
// unaligned borrowed storage.
float load4(TensorView const& v, std::size_t n, std::size_t c,
            std::size_t h, std::size_t w) {
    auto const& l = v.layout;
    auto p = l.offset + n*l.strides[0] + c*l.strides[1]
                      + h*l.strides[2] + w*l.strides[3];
    float value;
    std::memcpy(&value, v.storage.data() + p, sizeof(value));
    return value;
}

float load1(TensorView const& v, std::size_t i) {
    float value;
    std::memcpy(&value, v.storage.data() + v.layout.offset + i*v.layout.strides[0], sizeof(value));
    return value;
}

void store4(MutableTensorView const& v, std::size_t n, std::size_t c,
            std::size_t h, std::size_t w, float value) {
    auto const& l = v.layout;
    auto p = l.offset + n*l.strides[0] + c*l.strides[1]
                      + h*l.strides[2] + w*l.strides[3];
    std::memcpy(v.storage.data() + p, &value, sizeof(value));
}

// Output coordinates and kernel offsets are bounded by the checked padded
// extent, so their sum cannot overflow. Skip padding before subtracting it.
bool coordinate(std::size_t out, std::size_t k, std::size_t stride,
                std::size_t dilation, std::size_t pad, std::size_t size,
                std::size_t& pos) {
    auto p = out*stride + k*dilation;
    if (p < pad || p - pad >= size) return false;
    pos = p - pad;
    return true;
}

Result<Tensor> pool(TensorView input, const Pool2DOptions& o,
                    bool maximum, AverageDivisor divisor) {
    return detail::guard([&]() -> Result<Tensor> {
        if (divisor != AverageDivisor::valid_elements && divisor != AverageDivisor::full_kernel)
            return fail(ErrorCode::invalid_data, "Invalid average divisor");
        auto valid = detail::f32_view(input);
        if (!valid) return std::unexpected(valid.error());
        auto shape = pool2d_shape(input.shape(), o);
        if (!shape) return std::unexpected(shape.error());
        auto count = mul(o.kernel.h, o.kernel.w);
        if (!count) return std::unexpected(count.error());
        auto result = Tensor::allocate(DType::f32, *shape);
        if (!result) return std::unexpected(result.error());
        auto dst = result->view();
        auto const& s = input.shape();
        for (std::size_t n=0; n<(*shape)[0]; ++n)
        for (std::size_t c=0; c<(*shape)[1]; ++c)
        for (std::size_t y=0; y<(*shape)[2]; ++y)
        for (std::size_t x=0; x<(*shape)[3]; ++x) {
            float value = maximum ? -std::numeric_limits<float>::infinity() : 0.0f;
            Sum average;
            std::size_t used = 0;
            for (std::size_t ky=0; ky<o.kernel.h; ++ky) {
                std::size_t iy;
                if (!coordinate(y, ky, o.stride.h, o.dilation.h, o.padding.top, s[2], iy)) continue;
                for (std::size_t kx=0; kx<o.kernel.w; ++kx) {
                    std::size_t ix;
                    if (!coordinate(x, kx, o.stride.w, o.dilation.w, o.padding.left, s[3], ix)) continue;
                    float v = load4(input, n, c, iy, ix);
                    ++used;
                    if (maximum) {
                        if (std::isnan(v) || v > value) value = v;
                    } else average.add(v);
                }
            }
            if (!maximum) {
                auto d = divisor == AverageDivisor::full_kernel ? *count : used;
                value = d ? static_cast<float>(average.result() / static_cast<double>(d)) : 0.0f;
            }
            store4(dst, n, c, y, x, value);
        }
        return result;
    });
}

} // namespace

Result<Shape> conv2d_shape(const Shape& input, const Shape& weights, const Conv2DOptions& o) {
    return detail::guard([&]() -> Result<Shape> {
        if (input.size() != 4 || weights.size() != 4)
            return fail(ErrorCode::invalid_shape, "Expected NCHW input and OIHW weights");
        if (!o.groups || !input[1] || !weights[0] || input[1] % o.groups || weights[0] % o.groups ||
            weights[1] != input[1] / o.groups)
            return fail(ErrorCode::incompatible_shape, "Invalid convolution groups or channels");
        auto spatial = spatial_shape(input, {weights[2], weights[3]}, o.stride, o.padding, o.dilation);
        if (!spatial) return std::unexpected(spatial.error());
        return checked_shape({input[0], weights[0], spatial->h, spatial->w});
    });
}

Result<Tensor> conv2d(TensorView input, TensorView weights, const Conv2DOptions& o,
                      std::optional<TensorView> bias) {
    return detail::guard([&]() -> Result<Tensor> {
        auto a = detail::f32_view(input);
        if (!a) return std::unexpected(a.error());
        auto b = detail::f32_view(weights);
        if (!b) return std::unexpected(b.error());
        auto shape = conv2d_shape(input.shape(), weights.shape(), o);
        if (!shape) return std::unexpected(shape.error());
        if (bias) {
            auto status = detail::f32_view(*bias);
            if (!status) return std::unexpected(status.error());
            if (bias->shape().size() != 1 || bias->shape()[0] != (*shape)[1])
                return fail(ErrorCode::incompatible_shape, "Bias must have shape [O]");
        }
        auto result = Tensor::allocate(DType::f32, *shape);
        if (!result) return std::unexpected(result.error());
        auto dst = result->view();
        auto const& s = input.shape();
        auto const& k = weights.shape();
        auto outputs_per_group = k[0] / o.groups;
        for (std::size_t n=0; n<(*shape)[0]; ++n)
        for (std::size_t oc=0; oc<(*shape)[1]; ++oc)
        for (std::size_t y=0; y<(*shape)[2]; ++y)
        for (std::size_t x=0; x<(*shape)[3]; ++x) {
            Sum sum{bias ? load1(*bias, oc) : 0.0f};
            auto first_channel = (oc / outputs_per_group) * k[1];
            for (std::size_t ic=0; ic<k[1]; ++ic)
            for (std::size_t ky=0; ky<k[2]; ++ky) {
                std::size_t iy;
                if (!coordinate(y, ky, o.stride.h, o.dilation.h, o.padding.top, s[2], iy)) continue;
                for (std::size_t kx=0; kx<k[3]; ++kx) {
                    std::size_t ix;
                    if (!coordinate(x, kx, o.stride.w, o.dilation.w, o.padding.left, s[3], ix)) continue;
                    sum.add(static_cast<double>(load4(input, n, first_channel+ic, iy, ix)) * load4(weights, oc, ic, ky, kx));
                }
            }
            store4(dst, n, oc, y, x, static_cast<float>(sum.result()));
        }
        return result;
    });
}

Result<Shape> pool2d_shape(const Shape& input, const Pool2DOptions& o) {
    return detail::guard([&]() -> Result<Shape> {
        auto spatial = spatial_shape(input, o.kernel, o.stride, o.padding, o.dilation);
        if (!spatial) return std::unexpected(spatial.error());
        auto count = mul(o.kernel.h, o.kernel.w);
        if (!count) return std::unexpected(count.error());
        return checked_shape({input[0], input[1], spatial->h, spatial->w});
    });
}

Result<Tensor> max_pool2d(TensorView input, const Pool2DOptions& options) {
    return pool(input, options, true, AverageDivisor::valid_elements);
}

Result<Tensor> average_pool2d(TensorView input, const Pool2DOptions& options, AverageDivisor divisor) {
    return pool(input, options, false, divisor);
}

} // namespace cx::tensor
