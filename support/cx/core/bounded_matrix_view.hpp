#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "bounded.hpp"

#include <cstddef>
#include <functional>
#include <limits>
#include <span>
#include <type_traits>
#include <utility>

namespace cx {

// A checked two-dimensional view over a span. Strides are measured in elements.
// The span owns no storage; its backing elements must outlive this view.
template <class T> class BoundedMatrixView {
    std::span<T> storage_{};
    std::size_t rows_ = 0;
    std::size_t columns_ = 0;
    std::size_t row_stride_ = 0;
    std::size_t column_stride_ = 0;

    constexpr BoundedMatrixView(std::span<T> storage, std::size_t rows,
                                std::size_t columns, std::size_t row_stride,
                                std::size_t column_stride) noexcept
        : storage_(storage), rows_(rows), columns_(columns),
          row_stride_(row_stride), column_stride_(column_stride) {}

    [[nodiscard]] static constexpr Result<std::size_t>
    checked_offset(std::size_t row, std::size_t column, std::size_t row_stride,
                   std::size_t column_stride) noexcept {
        constexpr auto max = std::numeric_limits<std::size_t>::max();
        if (row != 0 && row_stride > max / row)
            return std::unexpected(Error::overflow());
        const auto ro = row * row_stride;
        if (column != 0 && column_stride > max / column)
            return std::unexpected(Error::overflow());
        const auto co = column * column_stride;
        if (ro > max - co)
            return std::unexpected(Error::overflow());
        return ro + co;
    }

  public:
    using element_type = T;

    constexpr BoundedMatrixView() noexcept = default;
    constexpr BoundedMatrixView(const BoundedMatrixView &) noexcept = default;
    constexpr BoundedMatrixView &operator=(const BoundedMatrixView &) noexcept = default;

    template <std::size_t Extent>
    [[nodiscard]] static constexpr Result<BoundedMatrixView>
    make(std::span<T, Extent> storage, std::size_t rows, std::size_t columns,
         std::size_t row_stride, std::size_t column_stride) noexcept {
        if (rows == 0 || columns == 0)
            return BoundedMatrixView(std::span<T>(storage), rows, columns,
                                     row_stride, column_stride);
        auto last = checked_offset(rows - 1, columns - 1, row_stride, column_stride);
        if (!last)
            return std::unexpected(last.error());
        if (*last >= storage.size())
            return std::unexpected(Error::out_of_range());
        return BoundedMatrixView(std::span<T>(storage), rows, columns,
                                 row_stride, column_stride);
    }

    template <class R>
        requires std::is_lvalue_reference_v<R &&> &&
                 requires(R &&range) { std::span<T>(range); }
    [[nodiscard]] static constexpr Result<BoundedMatrixView>
    make(R &&range, std::size_t rows, std::size_t columns,
         std::size_t row_stride, std::size_t column_stride)
        noexcept(noexcept(std::span<T>(range))) {
        return make(std::span<T>(range), rows, columns, row_stride, column_stride);
    }

    [[nodiscard]] constexpr std::size_t rows() const noexcept { return rows_; }
    [[nodiscard]] constexpr std::size_t columns() const noexcept { return columns_; }
    [[nodiscard]] constexpr std::size_t row_stride() const noexcept { return row_stride_; }
    [[nodiscard]] constexpr std::size_t column_stride() const noexcept { return column_stride_; }
    [[nodiscard]] constexpr std::span<T> storage() const noexcept { return storage_; }

    template <class... Explicit, detail::index_value Row, detail::index_value Column>
        requires(sizeof...(Explicit) == 0)
    [[nodiscard]] constexpr Result<std::reference_wrapper<T>>
    at(Row row, Column column) const noexcept {
        if (!detail::index_in_range(row, rows_) || !detail::index_in_range(column, columns_))
            return std::unexpected(Error::out_of_range(CoreOperation::try_at));
        auto offset = checked_offset(static_cast<std::size_t>(detail::unwrap_index(row)),
                                     static_cast<std::size_t>(detail::unwrap_index(column)),
                                     row_stride_, column_stride_);
        if (!offset)
            return std::unexpected(offset.error());
        if (*offset >= storage_.size())
            return std::unexpected(Error::out_of_range(CoreOperation::try_at));
        return std::ref(storage_[*offset]);
    }

    // Counts select logical elements, while positive steps compose with the
    // current element strides. Empty end slices never form a pointer.
    [[nodiscard]] constexpr Result<BoundedMatrixView>
    subview(std::size_t row, std::size_t column, std::size_t rows,
            std::size_t columns, std::size_t row_step = 1,
            std::size_t column_step = 1) const noexcept {
        if (!row_step || !column_step)
            return std::unexpected(Error::out_of_range(CoreOperation::slice));
        auto axis_fits = [](std::size_t origin, std::size_t count,
                            std::size_t extent, std::size_t step) constexpr {
            if (!count) return origin <= extent;
            return origin < extent && count - 1 <= (extent - 1 - origin) / step;
        };
        if (!axis_fits(row, rows, rows_, row_step) ||
            !axis_fits(column, columns, columns_, column_step))
            return std::unexpected(Error::out_of_range(CoreOperation::slice));
        constexpr auto max = std::numeric_limits<std::size_t>::max();
        if (row_stride_ > max / row_step || column_stride_ > max / column_step)
            return std::unexpected(Error::overflow(CoreOperation::slice));
        const auto row_stride = row_stride_ * row_step;
        const auto column_stride = column_stride_ * column_step;
        if (rows == 0 || columns == 0)
            return BoundedMatrixView(storage_, rows, columns, row_stride, column_stride);
        auto start = checked_offset(row, column, row_stride_, column_stride_);
        if (!start)
            return std::unexpected(start.error());
        if (*start >= storage_.size())
            return std::unexpected(Error::out_of_range(CoreOperation::slice));
        return BoundedMatrixView(storage_.subspan(*start), rows, columns,
                                 row_stride, column_stride);
    }

    [[nodiscard]] constexpr BoundedMatrixView transposed() const noexcept {
        return BoundedMatrixView(storage_, columns_, rows_, column_stride_, row_stride_);
    }
};

template<class T, std::size_t Extent>
[[nodiscard]] constexpr Result<BoundedMatrixView<T>> make_bounded_matrix_view(
    std::span<T, Extent> storage, std::size_t rows, std::size_t columns,
    std::size_t row_stride, std::size_t column_stride) noexcept {
    return BoundedMatrixView<T>::make(storage, rows, columns, row_stride, column_stride);
}

} // namespace cx
