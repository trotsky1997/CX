#include "pool.hpp"
#include "cpu_detail.hpp"
#include <cmath>
#include <cstring>
#include <limits>

namespace cx::tensor {
namespace {

using detail::fail;
constexpr std::size_t limit = std::numeric_limits<std::size_t>::max();

Result<std::size_t> add(std::size_t a, std::size_t b) {
    if (b > limit - a) return fail(ErrorCode::overflow, "Size addition overflow");
    return a + b;
}

Result<std::size_t> mul(std::size_t a, std::size_t b) {
    if (a && b > limit / a) return fail(ErrorCode::overflow, "Size multiplication overflow");
    return a * b;
}

Result<std::size_t> output_extent(std::size_t input, std::size_t kernel,
                                  std::size_t stride, std::size_t before,
                                  std::size_t after) {
    if (!kernel || !stride)
        return fail(ErrorCode::invalid_shape, "Kernel and stride must be positive");
    auto padded = add(input, before);
    if (!padded) return std::unexpected(padded.error());
    padded = add(*padded, after);
    if (!padded) return std::unexpected(padded.error());
    if (*padded < kernel) return std::size_t{0};
    return (*padded - kernel) / stride + 1;
}

bool intersects(std::size_t out, std::size_t stride, std::size_t kernel,
                std::size_t pad_before, std::size_t input_size) {
    // The output extent calculation proves out*stride + kernel is bounded by
    // the padded extent. Compare the window's padded coordinates to input.
    const std::size_t start = out * stride;
    const std::size_t end = start + kernel;
    return start < pad_before + input_size && end > pad_before;
}

std::size_t load_index(TensorView const& v, std::size_t n, std::size_t c,
                       std::size_t h, std::size_t w) {
    auto const& l = v.layout;
    return l.offset + n * l.strides[0] + c * l.strides[1]
                    + h * l.strides[2] + w * l.strides[3];
}

float load(TensorView const& v, std::size_t n, std::size_t c,
           std::size_t h, std::size_t w) {
    float value;
    const auto p = load_index(v, n, c, h, w);
    std::memcpy(&value, v.storage.data() + p, sizeof(value));
    return value;
}

void store(MutableTensorView const& v, std::size_t n, std::size_t c,
           std::size_t h, std::size_t w, float value) {
    auto const& l = v.layout;
    const auto p = l.offset + n * l.strides[0] + c * l.strides[1]
                            + h * l.strides[2] + w * l.strides[3];
    std::memcpy(v.storage.data() + p, &value, sizeof(value));
}

bool coordinate(std::size_t out, std::size_t kernel, std::size_t stride,
                std::size_t padding, std::size_t size, std::size_t& pos) {
    const auto padded_pos = out * stride + kernel;
    if (padded_pos < padding || padded_pos - padding >= size) return false;
    pos = padded_pos - padding;
    return true;
}

Result<Tensor> pool(TensorView input, const Pool2dOptions& o, bool maximum) {
    return detail::guard([&]() -> Result<Tensor> {
        auto valid = detail::f32_view(input);
        if (!valid) return std::unexpected(valid.error());
        auto shape = pool2d_shape(input.shape(), o);
        if (!shape) return std::unexpected(shape.error());
        auto kernel_count = mul(o.kernel_h, o.kernel_w);
        if (!kernel_count) return std::unexpected(kernel_count.error());
        auto result = Tensor::allocate(DType::f32, *shape);
        if (!result) return std::unexpected(result.error());
        auto dst = result->view();
        const auto& s = input.shape();
        for (std::size_t n = 0; n < (*shape)[0]; ++n)
        for (std::size_t c = 0; c < (*shape)[1]; ++c)
        for (std::size_t y = 0; y < (*shape)[2]; ++y)
        for (std::size_t x = 0; x < (*shape)[3]; ++x) {
            float value = maximum ? -std::numeric_limits<float>::infinity() : 0.0f;
            std::size_t used = 0;
            for (std::size_t ky = 0; ky < o.kernel_h; ++ky) {
                std::size_t iy;
                if (!coordinate(y, ky, o.stride_h, o.padding_top, s[2], iy)) continue;
                for (std::size_t kx = 0; kx < o.kernel_w; ++kx) {
                    std::size_t ix;
                    if (!coordinate(x, kx, o.stride_w, o.padding_left, s[3], ix)) continue;
                    const float sample = load(input, n, c, iy, ix);
                    ++used;
                    if (maximum) {
                        if (std::isnan(sample) || sample > value) value = sample;
                    } else {
                        value += sample;
                    }
                }
            }
            if (!maximum) {
                const auto divisor = o.count_include_pad.value_or(false) ? *kernel_count : used;
                value = divisor ? value / static_cast<float>(divisor) : 0.0f;
            }
            store(dst, n, c, y, x, value);
        }
        return result;
    });
}

} // namespace

Result<Shape> pool2d_shape(const Shape& input, const Pool2dOptions& o) {
    return detail::guard([&]() -> Result<Shape> {
        if (input.size() != 4) return fail(ErrorCode::invalid_shape, "Expected NCHW rank-4 input");
        auto h = output_extent(input[2], o.kernel_h, o.stride_h, o.padding_top, o.padding_bottom);
        if (!h) return std::unexpected(h.error());
        auto w = output_extent(input[3], o.kernel_w, o.stride_w, o.padding_left, o.padding_right);
        if (!w) return std::unexpected(w.error());
        auto kernel_count = mul(o.kernel_h, o.kernel_w);
        if (!kernel_count) return std::unexpected(kernel_count.error());
        if (*h && *w) {
            for (std::size_t y = 0; y < *h; ++y)
                if (!intersects(y, o.stride_h, o.kernel_h, o.padding_top, input[2]))
                    return fail(ErrorCode::invalid_shape, "Pooling window contains no input samples");
            for (std::size_t x = 0; x < *w; ++x)
                if (!intersects(x, o.stride_w, o.kernel_w, o.padding_left, input[3]))
                    return fail(ErrorCode::invalid_shape, "Pooling window contains no input samples");
        }
        auto layout = contiguous_layout(DType::f32, {input[0], input[1], *h, *w});
        if (!layout) return std::unexpected(layout.error());
        auto bytes = required_bytes(*layout);
        if (!bytes) return std::unexpected(bytes.error());
        return Shape{input[0], input[1], *h, *w};
    });
}

Result<Tensor> max_pool2d(TensorView input, const Pool2dOptions& options) {
    return pool(input, options, true);
}

Result<Tensor> average_pool2d(TensorView input, const Pool2dOptions& options) {
    return pool(input, options, false);
}

} // namespace cx::tensor
