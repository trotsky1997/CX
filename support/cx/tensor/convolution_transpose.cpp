#include "convolution_transpose.hpp"
#include "cpu_detail.hpp"
#include <cstring>
#include <cmath>
#include <limits>

namespace cx::tensor {
namespace {

using detail::fail;
constexpr auto limit = std::numeric_limits<std::size_t>::max();

Result<std::size_t> checked_add(std::size_t a, std::size_t b) {
    if (b > limit - a) return fail(ErrorCode::overflow, "Size addition overflow");
    return a + b;
}

Result<std::size_t> checked_mul(std::size_t a, std::size_t b) {
    if (a && b > limit / a) return fail(ErrorCode::overflow, "Size multiplication overflow");
    return a * b;
}

Result<std::size_t> transpose_extent(std::size_t input, std::size_t kernel,
                                     std::size_t stride, std::size_t dilation,
                                     std::size_t before, std::size_t after,
                                     std::size_t output_padding) {
    if (!kernel || !stride || !dilation)
        return fail(ErrorCode::invalid_shape, "Kernel, stride and dilation must be positive");
    if (output_padding >= stride && output_padding >= dilation)
        return fail(ErrorCode::invalid_shape, "Output padding must be smaller than stride or dilation");
    if (!input) {
        if (output_padding)
            return fail(ErrorCode::invalid_shape, "Empty input cannot have output padding");
        return std::size_t{0};
    }
    auto span = checked_mul(input - 1, stride);
    if (!span) return std::unexpected(span.error());
    auto spread = checked_mul(kernel - 1, dilation);
    if (!spread) return std::unexpected(spread.error());
    auto total = checked_add(*span, *spread);
    if (!total) return std::unexpected(total.error());
    total = checked_add(*total, 1);
    if (!total) return std::unexpected(total.error());
    total = checked_add(*total, output_padding);
    if (!total) return std::unexpected(total.error());
    if (before > *total || after > *total - before)
        return fail(ErrorCode::invalid_shape, "Padding exceeds transposed convolution extent");
    return *total - before - after;
}

// Called only after shape and storage validation. memcpy permits unaligned views.
std::size_t offset4(const Layout& l, std::size_t a, std::size_t b,
                    std::size_t c, std::size_t d) {
    return l.offset + a*l.strides[0] + b*l.strides[1] + c*l.strides[2] + d*l.strides[3];
}

float load4(const TensorView& v, std::size_t a, std::size_t b,
            std::size_t c, std::size_t d) {
    float value;
    std::memcpy(&value, v.storage.data() + offset4(v.layout, a, b, c, d), sizeof(value));
    return value;
}

float load_bias(const TensorView& v, std::size_t c) {
    float value;
    std::memcpy(&value, v.storage.data() + v.layout.offset + c*v.layout.strides[0], sizeof(value));
    return value;
}

void store4(const MutableTensorView& v, std::size_t n, std::size_t c,
            std::size_t y, std::size_t x, float value) {
    std::memcpy(v.storage.data() + offset4(v.layout, n, c, y, x), &value, sizeof(value));
}

// The checked uncropped extent guarantees these additions/products for
// an existing output coordinate and nonempty spatial input.
bool input_coordinate(std::size_t output,std::size_t kernel,std::size_t stride,
                      std::size_t dilation,std::size_t padding,
                      std::size_t input_extent,std::size_t& input) {
    const auto pos=output+padding, spread=kernel*dilation;
    if(pos<spread)return false;
    const auto delta=pos-spread;
    if(delta%stride)return false;
    input=delta/stride;
    return input<input_extent;
}

} // namespace

Result<Shape> conv_transpose2d_shape(const Shape& input, const Shape& weights,
                                    const ConvTranspose2DOptions& o) {
    return detail::guard([&]() -> Result<Shape> {
        if (input.size() != 4 || weights.size() != 4)
            return fail(ErrorCode::invalid_shape, "Expected NCHW input and IOHW weights");
        if (!o.groups || !input[1] || input[1] % o.groups || weights[0] != input[1] || !weights[1])
            return fail(ErrorCode::incompatible_shape, "Invalid transposed convolution groups or channels");
        auto channels = checked_mul(weights[1], o.groups);
        if (!channels) return std::unexpected(channels.error());
        auto h = transpose_extent(input[2], weights[2], o.stride.h, o.dilation.h,
                                  o.padding.top, o.padding.bottom, o.output_padding.h);
        if (!h) return std::unexpected(h.error());
        auto w = transpose_extent(input[3], weights[3], o.stride.w, o.dilation.w,
                                  o.padding.left, o.padding.right, o.output_padding.w);
        if (!w) return std::unexpected(w.error());
        Shape shape{input[0], *channels, *h, *w};
        auto layout = contiguous_layout(DType::f32, shape);
        if (!layout) return std::unexpected(layout.error());
        auto bytes = required_bytes(*layout);
        if (!bytes) return std::unexpected(bytes.error());
        return shape;
    });
}

Result<Tensor> conv_transpose2d(TensorView input, TensorView weights,
                               const ConvTranspose2DOptions& o,
                               std::optional<TensorView> bias) {
    return detail::guard([&]() -> Result<Tensor> {
        auto a = detail::f32_view(input);
        if (!a) return std::unexpected(a.error());
        auto b = detail::f32_view(weights);
        if (!b) return std::unexpected(b.error());
        auto shape = conv_transpose2d_shape(input.shape(), weights.shape(), o);
        if (!shape) return std::unexpected(shape.error());
        if (bias) {
            auto status = detail::f32_view(*bias);
            if (!status) return std::unexpected(status.error());
            if (bias->shape().size() != 1 || bias->shape()[0] != (*shape)[1])
                return fail(ErrorCode::incompatible_shape, "Bias must have shape [Cout]");
        }
        auto result = Tensor::allocate(DType::f32, *shape, o.max_bytes);
        if (!result) return std::unexpected(result.error());
        auto dst = result->view();
        const auto& s = input.shape();
        const auto& k = weights.shape();
        if (!(*shape)[0] || !(*shape)[2] || !(*shape)[3]) return result;
        const auto inputs_per_group = s[1] / o.groups;
        const auto outputs_per_group = k[1];
        // Gather each output's valid contributors, retaining a local F64
        // residual before one final narrowing. This avoids an extra output-
        // sized scratch allocation and preserves the existing byte budget.
        for(std::size_t n=0;n<(*shape)[0];++n)
        for(std::size_t c=0;c<(*shape)[1];++c) {
            const auto first_input=(c/outputs_per_group)*inputs_per_group;
            const auto oc=c%outputs_per_group;
            for(std::size_t oy=0;oy<(*shape)[2];++oy)
            for(std::size_t ox=0;ox<(*shape)[3];++ox) {
                double sum=bias?load_bias(*bias,c):0.0,correction=0.0;
                for(std::size_t ic=first_input;ic<first_input+inputs_per_group;++ic) {
                    // Descending kernel coordinates preserve original
                    // ascending contributing input coordinates per output.
                    for(std::size_t ky=k[2];ky-- >0;) {
                        std::size_t iy;
                        if(!input_coordinate(oy,ky,o.stride.h,o.dilation.h,o.padding.top,s[2],iy))continue;
                        for(std::size_t kx=k[3];kx-- >0;) {
                            std::size_t ix;
                            if(!input_coordinate(ox,kx,o.stride.w,o.dilation.w,o.padding.left,s[3],ix))continue;
                            const double term=static_cast<double>(load4(input,n,ic,iy,ix))*load4(weights,ic,oc,ky,kx);
                            const double next=sum+term;
                            if(std::isfinite(sum)&&std::isfinite(term))
                                correction+=std::abs(sum)>=std::abs(term)?(sum-next)+term:(term-next)+sum;
                            else correction=0;
                            sum=next;
                        }
                    }
                }
                store4(dst,n,c,oy,ox,static_cast<float>(sum+correction));
            }
        }
        return result;
    });
}

} // namespace cx::tensor
