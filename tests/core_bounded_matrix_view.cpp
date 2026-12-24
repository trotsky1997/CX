#include <cx/core.hpp>

#include <array>
#include <cassert>
#include <cstddef>
#include <limits>
#include <span>
#include <type_traits>

template<class R> concept temporary_matrix_source = requires(R&& value) {
    cx::BoundedMatrixView<int>::make(std::forward<R>(value), 2, 2, 2, 1);
};
static_assert(!temporary_matrix_source<std::array<int, 4>>);

int main() {
    std::array<int, 12> values{};
    for (std::size_t i = 0; i < values.size(); ++i)
        values[i] = static_cast<int>(i);

    auto matrix = cx::BoundedMatrixView<int>::make(std::span<int>(values), 3, 2, 4, 1);
    assert(matrix);
    assert(matrix->at(1, 1)->get() == 5);
    assert(!matrix->at(3, 0));

    auto inner = matrix->subview(1, 0, 2, 2);
    assert(inner && inner->at(1, 1)->get() == 9);
    auto transposed = matrix->transposed();
    assert(transposed.rows() == 2 && transposed.columns() == 3);
    assert(transposed.at(1, 2)->get() == 9);

    auto empty = cx::BoundedMatrixView<int>::make(std::span<int>(values), 0, 8,
                                                   std::numeric_limits<std::size_t>::max(), 1);
    assert(empty && !empty->at(0, 0));
    assert(!cx::BoundedMatrixView<int>::make(std::span<int>(values), 2, 2,
                                              std::numeric_limits<std::size_t>::max(), 2));
    assert(!cx::BoundedMatrixView<int>::make(std::span<int>(values), 4, 2, 4, 1));
    assert(cx::make_bounded_matrix_view(std::span<int>(values), 2, 2, 2, 1));
    assert(!matrix->subview(2, 0, 2, 1));
}
