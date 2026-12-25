#include <cx/tensor/index_ops.hpp>
#include <array>
#include <cassert>
#include <cstdlib>
#include <utility>
#include <limits>
#include <cmath>

using namespace cx::tensor;

namespace {

template<class T> T take(Result<T> result) {
    if (!result) std::abort();
    return std::move(*result);
}

void check(Result<void> result) {
    if (!result) std::abort();
}

TensorView borrow(const Tensor& tensor) { return tensor.view(); }

Tensor make_tensor(Shape shape, std::span<const float> values) {
    auto tensor = take(Tensor::allocate(DType::f32, shape));
    auto count = take(elements(shape));
    if (count != values.size()) std::abort();
    for (std::size_t n = 0; n < count; ++n)
        check(write_f32(tensor.view(), index_from_linear(shape, n), values[n]));
    return tensor;
}

void expect(TensorView tensor, const Shape& shape, std::span<const float> values) {
    assert(tensor.shape() == shape);
    assert(take(elements(shape)) == values.size());
    for (std::size_t n = 0; n < values.size(); ++n)
        assert(take(read_f32(tensor, index_from_linear(shape, n))) == values[n]);
}

void test_index_ops() {
    const std::array<float, 6> data{0, 1, 2, 3, 4, 5};
    auto base = make_tensor({2, 3}, data);
    auto trans_layout = take(transpose(base.layout(), Shape{1, 0}));
    TensorView trans{trans_layout, borrow(base).storage};

    auto gathered = take(gather(trans, 1, Indices{{3, 2}, {1, 0, 0, 1, 1, 1}}));
    const std::array<float, 6> gather_expected{3, 0, 1, 4, 5, 5};
    expect(borrow(gathered), {3, 2}, gather_expected);

    const std::array<std::int64_t, 3> indices{2, 0, 2};
    auto selected = take(index_select(base.view(), 1, indices));
    const std::array<float, 6> select_expected{2, 0, 2, 5, 3, 5};
    expect(borrow(selected), {2, 3}, select_expected);
    const std::array<std::int64_t, 2> rows{2, 0};
    auto trans_selected = take(index_select(trans, 0, rows));
    const std::array<float, 4> trans_expected{2, 5, 0, 3};
    expect(borrow(trans_selected), {2, 2}, trans_expected);

    const std::array<float, 6> update_data{1, 2, 3, 4, 5, 6};
    auto updates = make_tensor({3, 2}, update_data);
    auto update_layout = take(transpose(updates.layout(), Shape{1, 0}));
    TensorView update_view{update_layout, borrow(updates).storage};
    const std::array<std::int64_t, 3> destinations{1, 0, 1};
    auto scattered = take(scatter_add(base.view(), 1, destinations, update_view));
    const std::array<float, 6> scatter_expected{3, 7, 2, 7, 12, 5};
    expect(borrow(scattered), {2, 3}, scatter_expected);
    expect(base.view(), {2, 3}, data);

    auto sliced_updates=update_view;
    sliced_updates.layout=take(slice(update_view.layout,1,0,2));
    auto assigned = take(slice_assign(trans, 0, 0, 3, 2, sliced_updates));
    const std::array<float, 6> slice_expected{1, 3, 1, 4, 2, 4};
    expect(borrow(assigned), {3, 2}, slice_expected);
    expect(base.view(), {2, 3}, data);

    auto empty = take(index_select(base.view(), 1, {}));
    expect(borrow(empty), {2, 0}, {});
    auto empty_gather = take(gather(base.view(), 1, Indices{{2, 0}, {}}));
    expect(borrow(empty_gather), {2, 0}, {});
    auto unchanged = take(scatter_add(base.view(), 1, {}, borrow(empty)));
    expect(borrow(unchanged), {2, 3}, data);
    auto empty_slice = take(slice_assign(base.view(), 1, 2, 2, 1, borrow(empty)));
    expect(borrow(empty_slice), {2, 3}, data);

    const std::array<std::int64_t, 1> negative{-1}, outside{3};
    assert(!index_select(base.view(), 1, negative));
    assert(!index_select(base.view(), 1, outside));
    assert(!index_select(base.view(), 2, {}));
    assert(!gather(base.view(), 1, Indices{{2, 1}, {0}}));
    assert(!gather(base.view(), 1, Indices{{2, 1}, {0, -1}}));
    assert(!scatter_add(base.view(), 1, rows, base.view()));
    assert(!slice_assign(base.view(), 1, 0, 3, 0, base.view()));
    assert(!slice_assign(base.view(), 1, 2, 1, 1, base.view()));
    assert(!slice_assign(base.view(), 1, 0, 4, 1, base.view()));
    assert(!slice_assign(base.view(), 1, 0, 2, 1, base.view()));
    assert(!index_select(base.view(), 1, indices, 1));

    // Rank-three selection on a middle axis, with aliased borrowed updates.
    const std::array<float, 8> cube_data{0, 1, 2, 3, 4, 5, 6, 7};
    auto cube = make_tensor({2, 2, 2}, cube_data);
    const std::array<std::int64_t, 2> reverse{1, 0};
    auto reversed = take(index_select(cube.view(), 1, reverse));
    const std::array<float, 8> reverse_expected{2, 3, 0, 1, 6, 7, 4, 5};
    expect(borrow(reversed), {2, 2, 2}, reverse_expected);
    auto added = take(scatter_add(cube.view(), 1, reverse, cube.view()));
    const std::array<float, 8> added_expected{2, 4, 2, 4, 10, 12, 10, 12};
    expect(borrow(added), {2, 2, 2}, added_expected);
    expect(cube.view(), {2, 2, 2}, cube_data);
}

void test_repeated_scatter_precision() {
    const float max=std::numeric_limits<float>::max();
    const std::array<float,4> base_values{max,9,max,8};
    const std::array<float,4> updates{1,-max,2,-max};
    const std::array<std::int64_t,2> indices{0,0};
    auto base=make_tensor({2,2},base_values),u=make_tensor({2,2},updates);
    auto added=take(scatter_add(base.view(),1,indices,u.view(),4*sizeof(float)));
    const std::array<float,4> expected{1,9,2,8};
    expect(added.view(),{2,2},expected);
    expect(base.view(),{2,2},base_values);
    assert(!scatter_add(base.view(),1,indices,u.view(),4*sizeof(float)-1));
    auto empty=take(Tensor::allocate(DType::f32,{2,0}));
    auto out=take(scatter_add(base.view(),1,{},empty.view()));
    expect(out.view(),{2,2},base_values);
}

} // namespace

int main() { test_index_ops(); test_repeated_scatter_precision(); }
