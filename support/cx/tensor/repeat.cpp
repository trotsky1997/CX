// SPDX-License-Identifier: Apache-2.0
#include "repeat.hpp"
#include "cpu_detail.hpp"
#include <algorithm>
#include <cstring>
#include <limits>
#include <utility>

namespace cx::tensor {
namespace {

Result<std::size_t> multiply_extent(std::size_t a, std::size_t b) {
    if (b != 0 && a > std::numeric_limits<std::size_t>::max() / b)
        return detail::fail(ErrorCode::overflow, "Repeated extent overflows");
    return a * b;
}

Result<void> check_axis(TensorView input, std::size_t axis) {
    auto status = detail::view_status(input);
    if (!status) return status;
    if (axis >= input.shape().size())
        return detail::fail(ErrorCode::invalid_axis, "Repeat axis is outside input rank");
    return {};
}

// Allocate through Tensor so shape, dtype, byte limits and allocation errors
// follow the same rules as other owning tensors. Locate each source element
// using the original byte strides and offset. The destination is contiguous.
template<class SourceIndex>
Result<Tensor> materialize(TensorView input, Shape shape, std::size_t max_bytes,
                           SourceIndex&& source_index) {
    auto output = Tensor::allocate(input.dtype(), shape, max_bytes);
    if (!output) return std::unexpected(output.error());
    auto count = elements(shape);
    if (!count) return std::unexpected(count.error());
    auto destination = output->view();
    const auto width = element_size(input.dtype());
    for (std::size_t n = 0; n < *count; ++n) {
        auto index = index_from_linear(shape, n);
        auto source = source_index(index);
        auto offset = locate(input.layout, source, input.storage.size());
        if (!offset) return std::unexpected(offset.error());
        // Tensor::allocate has already checked the total byte size.
        std::memcpy(destination.storage.data() + n * width,
                    input.storage.data() + *offset, width);
    }
    return std::move(*output);
}

} // namespace

Result<Tensor> tile(TensorView input, Shape repetitions, std::size_t max_bytes) {
    return detail::guard([&]() -> Result<Tensor> {
        auto status = detail::view_status(input);
        if (!status) return std::unexpected(status.error());
        if (repetitions.size() != input.shape().size())
            return detail::fail(ErrorCode::invalid_shape, "Tile repetitions must match input rank");
        Shape shape(input.shape().size());
        for (std::size_t d = 0; d < shape.size(); ++d) {
            auto extent = multiply_extent(input.shape()[d], repetitions[d]);
            if (!extent) return std::unexpected(extent.error());
            shape[d] = *extent;
        }
        return materialize(input, std::move(shape), max_bytes, [&](Shape index) {
            // This mapping is called only for nonempty outputs, so each
            // corresponding input extent is positive.
            for (std::size_t d = 0; d < index.size(); ++d)
                index[d] %= input.shape()[d];
            return index;
        });
    });
}

Result<Tensor> repeat_interleave(TensorView input, std::size_t axis,
                                 std::span<const std::size_t> counts,
                                 std::size_t max_bytes) {
    return detail::guard([&]() -> Result<Tensor> {
        auto status = check_axis(input, axis);
        if (!status) return std::unexpected(status.error());
        if (counts.size() != input.shape()[axis])
            return detail::fail(ErrorCode::incompatible_shape, "Repeat counts must match axis extent");
        // Cumulative ends allow zero counts and map output coordinates to
        // their source with upper_bound, including consecutive zero counts.
        Shape ends;
        ends.reserve(counts.size());
        std::size_t total = 0;
        for (auto count : counts) {
            if (count > std::numeric_limits<std::size_t>::max() - total)
                return detail::fail(ErrorCode::overflow, "Sum of repeat counts overflows");
            total += count;
            ends.push_back(total);
        }
        Shape shape = input.shape();
        shape[axis] = total;
        return materialize(input, std::move(shape), max_bytes, [&](Shape index) {
            index[axis] = static_cast<std::size_t>(
                std::upper_bound(ends.begin(), ends.end(), index[axis]) - ends.begin());
            return index;
        });
    });
}

Result<Tensor> repeat_interleave(TensorView input, std::size_t axis,
                                 std::size_t count, std::size_t max_bytes) {
    return detail::guard([&]() -> Result<Tensor> {
        auto status = check_axis(input, axis);
        if (!status) return std::unexpected(status.error());
        auto extent = multiply_extent(input.shape()[axis], count);
        if (!extent) return std::unexpected(extent.error());
        Shape shape = input.shape();
        shape[axis] = *extent;
        return materialize(input, std::move(shape), max_bytes, [&](Shape index) {
            // A zero count produces an empty output, so this is never zero
            // when the mapping is invoked.
            index[axis] /= count;
            return index;
        });
    });
}

} // namespace cx::tensor
