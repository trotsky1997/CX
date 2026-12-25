// SPDX-License-Identifier: Apache-2.0
#include "sort.hpp"
#include "cpu_detail.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

namespace cx::tensor {
namespace {

struct Entry {
    float value;
    std::size_t index;
};

Result<SortResult> sort_axis(TensorView input, std::size_t axis,
                             std::size_t k, SortOrder order,
                             std::size_t max_bytes) {
    if (auto status = detail::f32_view(input); !status)
        return std::unexpected(status.error());
    const auto& shape = input.layout.shape;
    if (axis >= shape.size())
        return detail::fail(ErrorCode::bounds, "Sort axis is out of range");
    if (order != SortOrder::ascending && order != SortOrder::descending)
        return detail::fail(ErrorCode::unsupported, "Unknown sort order");
    const std::size_t extent = shape[axis];
    if (k > extent)
        return detail::fail(ErrorCode::bounds, "Top-k exceeds the axis extent");

    Shape output_shape = shape;
    output_shape[axis] = k;
    auto count = elements(output_shape);
    if (!count) return std::unexpected(count.error());
    // Result ownership includes both values and axis indices.
    // Division avoids overflowing the combined byte computation.
    if (*count > max_bytes / (sizeof(float) + sizeof(std::int64_t)))
        return detail::fail(ErrorCode::allocation, "Sort values and indices exceed combined result byte budget");
    auto values = Tensor::allocate(DType::f32, output_shape, max_bytes);
    if (!values) return std::unexpected(values.error());
    Indices indices{output_shape, {}};
    indices.values.resize(*count);
    if (*count == 0)
        return SortResult{std::move(*values), std::move(indices)};

    if (extent - 1 > static_cast<std::uintmax_t>(
                         std::numeric_limits<std::int64_t>::max()))
        return detail::fail(ErrorCode::bounds, "Axis indices exceed I64 range");

    Shape outer_shape = shape;
    outer_shape.erase(outer_shape.begin() + axis);
    auto groups = elements(outer_shape);
    if (!groups) return std::unexpected(groups.error());
    std::vector<Entry> entries;
    entries.reserve(extent);
    const auto before = [order](const Entry& a, const Entry& b) {
        const bool a_nan = std::isnan(a.value);
        const bool b_nan = std::isnan(b.value);
        if (a_nan != b_nan) return !a_nan;
        if (!a_nan && a.value != b.value)
            return order == SortOrder::ascending ? a.value < b.value
                                                  : a.value > b.value;
        return a.index < b.index;
    };
    auto output = values->view();
    for (std::size_t group = 0; group < *groups; ++group) {
        const auto outer = index_from_linear(outer_shape, group);
        entries.clear();
        for (std::size_t i = 0; i < extent; ++i) {
            auto index = detail::axis_index(shape, axis, outer, i);
            auto value = read_f32(input, index);
            if (!value) return std::unexpected(value.error());
            entries.push_back({*value, i});
        }
        std::sort(entries.begin(), entries.end(), before);
        for (std::size_t i = 0; i < k; ++i) {
            auto index = detail::axis_index(output_shape, axis, outer, i);
            auto written = write_f32(output, index, entries[i].value);
            if (!written) return std::unexpected(written.error());
            // Indices use logical row-major order independently of input strides.
            std::size_t linear = 0;
            for (std::size_t d = 0; d < output_shape.size(); ++d)
                linear = linear * output_shape[d] + index[d];
            indices.values[linear] = static_cast<std::int64_t>(entries[i].index);
        }
    }
    return SortResult{std::move(*values), std::move(indices)};
}

} // namespace

Result<SortResult> sort(TensorView input, std::size_t axis, SortOrder order,
                        std::size_t max_bytes) {
    return detail::guard([&]() -> Result<SortResult> {
        if (axis >= input.layout.shape.size())
            return detail::fail(ErrorCode::bounds, "Sort axis is out of range");
        return sort_axis(input, axis, input.layout.shape[axis], order, max_bytes);
    });
}

Result<SortResult> top_k(TensorView input, std::size_t axis, std::size_t k,
                         TopKMode mode, std::size_t max_bytes) {
    return detail::guard([&]() -> Result<SortResult> {
        if (mode != TopKMode::largest && mode != TopKMode::smallest)
            return detail::fail(ErrorCode::unsupported, "Unknown top-k mode");
        return sort_axis(input, axis, k, mode == TopKMode::largest
                         ? SortOrder::descending : SortOrder::ascending, max_bytes);
    });
}

} // namespace cx::tensor
