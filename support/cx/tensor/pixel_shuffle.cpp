// SPDX-License-Identifier: Apache-2.0
#include "pixel_shuffle.hpp"
#include <array>
#include <limits>
#include <utility>

namespace cx::tensor {
namespace {

Result<std::size_t> checked_product(std::size_t a, std::size_t b) {
    if (b != 0 && a > std::numeric_limits<std::size_t>::max() / b)
        return std::unexpected(Error{ErrorCode::overflow, "pixel rearrangement dimension overflow"});
    return a * b;
}

Result<Shape> rearranged_shape(const Shape& input, std::size_t scale, bool shuffle) {
    if (input.size() != 4)
        return std::unexpected(Error{ErrorCode::invalid_shape, "pixel rearrangement requires NCHW rank 4"});
    if (scale == 0)
        return std::unexpected(Error{ErrorCode::invalid_shape, "pixel rearrangement scale must be positive"});
    auto square = checked_product(scale, scale);
    if (!square) return std::unexpected(square.error());

    Shape output = input;
    if (shuffle) {
        if (input[1] % *square != 0)
            return std::unexpected(Error{ErrorCode::incompatible_shape, "input channels must be divisible by scale squared"});
        auto h = checked_product(input[2], scale);
        if (!h) return std::unexpected(h.error());
        auto w = checked_product(input[3], scale);
        if (!w) return std::unexpected(w.error());
        output[1] = input[1] / *square;
        output[2] = *h;
        output[3] = *w;
    } else {
        if (input[2] % scale != 0 || input[3] % scale != 0)
            return std::unexpected(Error{ErrorCode::incompatible_shape, "input spatial dimensions must be divisible by scale"});
        auto c = checked_product(input[1], *square);
        if (!c) return std::unexpected(c.error());
        output[1] = *c;
        output[2] = input[2] / scale;
        output[3] = input[3] / scale;
    }
    // Check logical element counts even when no allocation is requested.
    auto count = elements(output);
    if (!count) return std::unexpected(count.error());
    return output;
}

Result<Tensor> rearrange(TensorView input, std::size_t scale, bool shuffle,
                         std::size_t max_bytes, std::stop_token stop) {
    if (input.dtype() != DType::f32)
        return std::unexpected(Error{ErrorCode::dtype, "pixel rearrangement requires f32"});
    auto shape = rearranged_shape(input.shape(), scale, shuffle);
    if (!shape) return std::unexpected(shape.error());
    auto bytes = required_bytes(input.layout);
    if (!bytes) return std::unexpected(bytes.error());
    if (*bytes > input.storage.size())
        return std::unexpected(Error{ErrorCode::bounds, "input layout exceeds storage"});
    if (stop.stop_requested())
        return std::unexpected(Error{ErrorCode::cancelled, "pixel rearrangement cancelled"});

    auto output = Tensor::allocate(DType::f32, *shape, max_bytes);
    if (!output) return std::unexpected(output.error());
    auto count = elements(*shape);
    if (!count) return std::unexpected(count.error());
    auto dst = output->view();
    // Iterate over logical output indices. read_f32 and write_f32 respect
    // byte strides, offsets and storage bounds, including unaligned views.
    for (std::size_t linear = 0; linear < *count; ++linear) {
        if (stop.stop_requested())
            return std::unexpected(Error{ErrorCode::cancelled, "pixel rearrangement cancelled"});
        const auto index = index_from_linear(*shape, linear);
        std::array<std::size_t, 4> src{};
        if (shuffle) {
            const auto dy = index[2] % scale;
            const auto dx = index[3] % scale;
            src = {index[0], (index[1] * scale + dy) * scale + dx,
                   index[2] / scale, index[3] / scale};
        } else {
            const auto block = index[1] % (scale * scale);
            src = {index[0], index[1] / (scale * scale),
                   index[2] * scale + block / scale,
                   index[3] * scale + block % scale};
        }
        auto value = read_f32(input, src);
        if (!value) return std::unexpected(value.error());
        auto written = write_f32(dst, index, *value);
        if (!written) return std::unexpected(written.error());
    }
    return std::move(*output);
}

} // namespace

Result<Shape> pixel_shuffle_shape(const Shape& input, std::size_t scale) {
    return rearranged_shape(input, scale, true);
}

Result<Shape> pixel_unshuffle_shape(const Shape& input, std::size_t scale) {
    return rearranged_shape(input, scale, false);
}

Result<Tensor> pixel_shuffle(TensorView input, std::size_t scale,
                             std::size_t max_bytes, std::stop_token stop) {
    return rearrange(std::move(input), scale, true, max_bytes, stop);
}

Result<Tensor> pixel_unshuffle(TensorView input, std::size_t scale,
                               std::size_t max_bytes, std::stop_token stop) {
    return rearrange(std::move(input), scale, false, max_bytes, stop);
}

} // namespace cx::tensor
