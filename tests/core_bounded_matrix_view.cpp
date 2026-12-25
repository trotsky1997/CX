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

struct ThrowingRange {
    int value[4]{};
    int* begin() noexcept { return value; }
    int* end() noexcept { return value+4; }
    int* data() { throw 41; }
    std::size_t size() noexcept { return 4; }
};
static_assert(!noexcept(cx::BoundedMatrixView<int>::make(std::declval<ThrowingRange&>(),2,2,2,1)));

int main() {
    ThrowingRange throwing;
    bool observed=false;
    try {(void)cx::BoundedMatrixView<int>::make(throwing,2,2,2,1);}
    catch(int code){observed=code==41;}
    assert(observed);
    std::array<int, 12> values{};
    for (std::size_t i = 0; i < values.size(); ++i)
        values[i] = static_cast<int>(i);

    auto matrix = cx::BoundedMatrixView<int>::make(std::span<int>(values), 3, 2, 4, 1);
    assert(matrix);
    assert(matrix->at(1, 1)->get() == 5);
    using Row=cx::Bounded<int,-2,8>;using Col=cx::Bounded<std::uint64_t,0,9>;
    assert(matrix->at(*Row::make(1),*Col::make(1))->get()==5);
    assert(!matrix->at(*Row::make(-1),0));
    assert(!matrix->at(0,std::numeric_limits<std::uint64_t>::max()));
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
    auto stepped=matrix->subview(0,0,2,2,2,1);
    assert(stepped&&stepped->row_stride()==8&&stepped->at(1,1)->get()==9);
    auto empty_end=matrix->subview(3,0,0,2,3,1);
    assert(empty_end&&empty_end->rows()==0&&!empty_end->at(0,0));
    const auto max=std::numeric_limits<std::size_t>::max();
    auto too_wide=matrix->subview(0,0,1,1,max,1);
    assert(!too_wide&&too_wide.error().kind()==cx::ErrorCode::overflow&&
        too_wide.error().operation_id()==cx::CoreOperation::slice);
    for(auto bad:{matrix->subview(0,0,1,1,0,1),matrix->subview(1,0,2,1,2,1),
                  matrix->subview(0,0,1,3,1,2)})
        assert(!bad&&bad.error().kind()==cx::ErrorCode::out_of_range);
}
