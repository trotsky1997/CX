// SPDX-License-Identifier: Apache-2.0
#include "pad.hpp"
#include "cpu_detail.hpp"

#include <cstring>
#include <limits>

namespace cx::tensor {
namespace {

Result<Shape> padded_shape(TensorView input,
                           std::span<const std::size_t> before,
                           std::span<const std::size_t> after) {
    const auto rank = input.shape().size();
    if (rank > max_rank)
        return detail::fail(ErrorCode::invalid_shape, "Tensor rank exceeds maximum");
    if (before.size() != rank || after.size() != rank)
        return detail::fail(ErrorCode::invalid_shape, "Padding dimensions differ from input rank");

    Shape shape(rank);
    const auto limit = std::numeric_limits<std::size_t>::max();
    for (std::size_t d = 0; d < rank; ++d) {
        const auto extent = input.shape()[d];
        if (before[d] > limit - extent || after[d] > limit - extent - before[d])
            return detail::fail(ErrorCode::overflow, "Padded extent overflows");
        shape[d] = before[d] + extent + after[d];
    }
    auto count = elements(shape);
    if (!count) return std::unexpected(count.error());
    return shape;
}

Result<void> validate_input(TensorView input) {
    auto bytes = required_bytes(input.layout);
    if (!bytes) return std::unexpected(bytes.error());
    if (*bytes > input.storage.size())
        return detail::fail(ErrorCode::bounds, "Tensor layout exceeds borrowed storage");
    if (element_size(input.dtype()) == 0)
        return detail::fail(ErrorCode::dtype, "Unsupported tensor dtype");
    return {};
}

Result<Tensor> pad_copy(TensorView input,
                        std::span<const std::size_t> before,
                        std::span<const std::size_t> after,
                        const std::byte* constant,
                        PadMode mode,
                        bool constant_mode,
                        std::size_t max_bytes) {
    return detail::guard([&]() -> Result<Tensor> {
        auto status = validate_input(input);
        if (!status) return std::unexpected(status.error());
        auto shape_result = padded_shape(input, before, after);
        if (!shape_result) return std::unexpected(shape_result.error());
        const Shape& shape = *shape_result;

        if (!constant_mode) {
            for (std::size_t d = 0; d < input.shape().size(); ++d) {
                if ((before[d] != 0 || after[d] != 0) && input.shape()[d] == 0)
                    return detail::fail(ErrorCode::invalid_shape, "Cannot edge-pad an empty axis");
                if (mode == PadMode::reflect && input.shape()[d] < 2 &&
                    (before[d] != 0 || after[d] != 0))
                    return detail::fail(ErrorCode::invalid_shape, "Reflect padding requires padded axes of extent at least two");
            }
        }

        auto output = Tensor::allocate(input.dtype(), shape, max_bytes);
        if (!output) return std::unexpected(output.error());
        auto count = elements(shape);
        if (!count) return std::unexpected(count.error());
        auto destination = output->view();
        const auto item_size = element_size(input.dtype());

        for (std::size_t linear = 0; linear < *count; ++linear) {
            Shape target = index_from_linear(shape, linear);
            Shape source(target.size());
            bool inside = true;
            for (std::size_t d = 0; d < target.size(); ++d) {
                const auto output_coordinate = target[d];
                const auto extent = input.shape()[d];
                if (output_coordinate >= before[d] && output_coordinate - before[d] < extent) {
                    source[d] = output_coordinate - before[d];
                    continue;
                }
                inside = false;
                if (constant_mode) continue;
                if (mode == PadMode::edge) {
                    source[d] = output_coordinate < before[d] ? 0 : extent - 1;
                } else {
                    // Reflect has period 2 * (extent - 1). Reduce each side
                    // independently to avoid overflow in the padded coordinate.
                    const auto span = extent - 1;
                    if (output_coordinate < before[d]) {
                        const auto distance = before[d] - output_coordinate;
                        const auto remainder = distance % (span * 2);
                        source[d] = remainder <= span ? remainder : span * 2 - remainder;
                    } else {
                        const auto distance = output_coordinate - before[d] - extent + 1;
                        const auto remainder = distance % (span * 2);
                        source[d] = remainder < span ? extent - 2 - remainder
                                                     : remainder - span;
                    }
                }
            }

            auto dst_offset = locate(destination.layout, target, destination.storage.size());
            if (!dst_offset) return std::unexpected(dst_offset.error());
            if (constant_mode && !inside) {
                std::memcpy(destination.storage.data() + *dst_offset, constant, item_size);
            } else {
                auto src_offset = locate(input.layout, source, input.storage.size());
                if (!src_offset) return std::unexpected(src_offset.error());
                std::memcpy(destination.storage.data() + *dst_offset,
                            input.storage.data() + *src_offset, item_size);
            }
        }
        return std::move(*output);
    });
}

} // namespace

Result<Tensor> pad_constant(TensorView input,
                            std::span<const std::size_t> before,
                            std::span<const std::size_t> after,
                            std::span<const std::byte> value_bytes,
                            std::size_t max_bytes) {
    if (value_bytes.size() != element_size(input.dtype()))
        return detail::fail(ErrorCode::invalid_data, "Constant padding value must match element size");
    return pad_copy(input, before, after, value_bytes.data(), PadMode::edge, true, max_bytes);
}

Result<Tensor> pad_zero(TensorView input,
                        std::span<const std::size_t> before,
                        std::span<const std::size_t> after,
                        std::size_t max_bytes) {
    const std::size_t size = element_size(input.dtype());
    if (size == 0) return detail::fail(ErrorCode::dtype, "Unsupported tensor dtype");
    const std::byte zero{};
    return detail::guard([&]() -> Result<Tensor> {
        std::vector<std::byte> value(size, zero);
        return pad_constant(input, before, after, value, max_bytes);
    });
}

Result<Tensor> pad_f32_value(TensorView input,
                             std::span<const std::size_t> before,
                             std::span<const std::size_t> after,
                             float value,
                             std::size_t max_bytes) {
    if (input.dtype() != DType::f32)
        return detail::fail(ErrorCode::dtype, "Numeric constant padding requires f32 input");
    const auto* bytes = reinterpret_cast<const std::byte*>(&value);
    return pad_constant(input, before, after, std::span<const std::byte>(bytes, sizeof(value)), max_bytes);
}

Result<Tensor> pad(TensorView input,
                   std::span<const std::size_t> before,
                   std::span<const std::size_t> after,
                   PadMode mode,
                   std::size_t max_bytes) {
    if (mode != PadMode::edge && mode != PadMode::reflect)
        return detail::fail(ErrorCode::unsupported, "Unsupported padding mode");
    return pad_copy(input, before, after, nullptr, mode, false, max_bytes);
}

Result<Tensor> pad_edge(TensorView input,
                        std::span<const std::size_t> before,
                        std::span<const std::size_t> after,
                        std::size_t max_bytes) {
    return pad(input, before, after, PadMode::edge, max_bytes);
}

Result<Tensor> pad_reflect(TensorView input,
                           std::span<const std::size_t> before,
                           std::span<const std::size_t> after,
                           std::size_t max_bytes) {
    return pad(input, before, after, PadMode::reflect, max_bytes);
}

} // namespace cx::tensor
