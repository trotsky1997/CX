// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/sort.hpp>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <span>
#include <vector>

namespace {
using namespace cx::tensor;

Tensor make_tensor(Shape shape, std::initializer_list<float> data) {
    auto tensor = Tensor::allocate(DType::f32, shape);
    assert(tensor);
    auto count = elements(shape);
    assert(count && *count == data.size());
    std::size_t i = 0;
    for (float value : data) {
        auto index = index_from_linear(shape, i++);
        auto written = write_f32(tensor->view(), index, value);
        assert(written);
    }
    return std::move(*tensor);
}

void expect_values(const Tensor& tensor, std::initializer_list<float> expected) {
    auto count = elements(tensor.shape());
    assert(count && *count == expected.size());
    std::size_t i = 0;
    for (float value : expected) {
        auto actual = read_f32(tensor.view(), index_from_linear(tensor.shape(), i++));
        assert(actual);
        assert(std::isnan(value) ? std::isnan(*actual) : *actual == value);
    }
}

void expect_indices(const SortResult& result,
                    std::initializer_list<std::int64_t> expected) {
    assert(result.indices.shape == result.values.shape());
    assert(result.indices.values == std::vector<std::int64_t>(expected));
}

void test_axes() {
    auto input = make_tensor({2, 3}, {3, 1, 2, 0, 5, 4});
    auto rows = cx::tensor::sort(input.view(), 1);
    assert(rows);
    assert(rows->values.shape() == Shape({2, 3}));
    expect_values(rows->values, {1, 2, 3, 0, 4, 5});
    expect_indices(*rows, {1, 2, 0, 0, 2, 1});
    auto columns = cx::tensor::sort(input.view(), 0, SortOrder::descending);
    assert(columns);
    expect_values(columns->values, {3, 5, 4, 0, 1, 2});
    expect_indices(*columns, {0, 1, 1, 1, 0, 0});
    expect_values(input, {3, 1, 2, 0, 5, 4});

    auto cube = make_tensor({2, 2, 2}, {4, 1, 3, 2, 0, 6, 5, 7});
    auto middle = cx::tensor::sort(cube.view(), 1);
    assert(middle);
    expect_values(middle->values, {3, 1, 4, 2, 0, 6, 5, 7});
    expect_indices(*middle, {1, 0, 0, 1, 0, 0, 1, 1});
}

void test_top_k() {
    auto input = make_tensor({2, 4}, {2, 5, 5, 1, 4, 4, 0, 3});
    auto largest = top_k(input.view(), 1, 2);
    assert(largest);
    assert(largest->values.shape() == Shape({2, 2}));
    expect_values(largest->values, {5, 5, 4, 4});
    expect_indices(*largest, {1, 2, 0, 1});
    auto smallest = top_k(input.view(), 0, 1, TopKMode::smallest);
    assert(smallest);
    assert(smallest->values.shape() == Shape({1, 4}));
    expect_values(smallest->values, {2, 4, 0, 1});
    expect_indices(*smallest, {0, 1, 1, 0});
    auto zero = top_k(input.view(), 1, 0);
    assert(zero && zero->values.shape() == Shape({2, 0}));
    assert(zero->indices.values.empty());
    auto full = top_k(input.view(), 1, 4);
    assert(full);
    expect_indices(*full, {1, 2, 0, 3, 0, 1, 3, 2});
    auto excessive = top_k(input.view(), 1, 5);
    assert(!excessive && excessive.error().code == ErrorCode::bounds);
    auto axis = cx::tensor::sort(input.view(), 2);
    assert(!axis && axis.error().code == ErrorCode::bounds);
}

void test_strided_view() {
    auto input = make_tensor({2, 3}, {3, 1, 2, 6, 4, 5});
    // Transpose the logical dimensions and their byte strides. Storage remains
    // borrowed from the original tensor throughout the operation.
    TensorView transposed = static_cast<TensorView>(input.view());
    std::swap(transposed.layout.shape[0], transposed.layout.shape[1]);
    std::swap(transposed.layout.strides[0], transposed.layout.strides[1]);
    auto result = cx::tensor::sort(transposed, 0);
    assert(result);
    assert(result->values.shape() == Shape({3, 2}));
    expect_values(result->values, {1, 4, 2, 5, 3, 6});
    expect_indices(*result, {1, 1, 2, 2, 0, 0});
    auto selected = top_k(transposed, 1, 1);
    assert(selected);
    expect_values(selected->values, {6, 4, 5});
    expect_indices(*selected, {1, 1, 1});
}

void test_nan_and_ties() {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    auto input = make_tensor({8}, {nan, 0.0f, -0.0f, 2, nan, -inf, inf, 2});
    auto ascending = cx::tensor::sort(input.view(), 0);
    assert(ascending);
    expect_values(ascending->values, {-inf, 0, 0, 2, 2, inf, nan, nan});
    expect_indices(*ascending, {5, 1, 2, 3, 7, 6, 0, 4});
    const std::size_t zero_index[] = {2};
    auto negative_zero = read_f32(ascending->values.view(), zero_index);
    assert(negative_zero && std::signbit(*negative_zero));
    auto descending = cx::tensor::sort(input.view(), 0, SortOrder::descending);
    assert(descending);
    expect_values(descending->values, {inf, 2, 2, 0, 0, -inf, nan, nan});
    expect_indices(*descending, {6, 3, 7, 1, 2, 5, 0, 4});
    auto top = top_k(input.view(), 0, 7);
    assert(top);
    expect_indices(*top, {6, 3, 7, 1, 2, 5, 0});
}

void test_owned_result_budget() {
    auto input=make_tensor({3},{3,1,2});
    constexpr std::size_t item=sizeof(float)+sizeof(std::int64_t);
    auto rejected=cx::tensor::sort(input.view(),0,SortOrder::ascending,3*item-1);
    assert(!rejected&&rejected.error().code==ErrorCode::allocation);
    auto sorted=cx::tensor::sort(input.view(),0,SortOrder::ascending,3*item);
    assert(sorted);expect_values(sorted->values,{1,2,3});expect_indices(*sorted,{1,2,0});
    auto too_small=top_k(input.view(),0,2,TopKMode::largest,2*item-1);
    assert(!too_small&&too_small.error().code==ErrorCode::allocation);
    auto selected=top_k(input.view(),0,2,TopKMode::largest,2*item);
    assert(selected);expect_values(selected->values,{3,2});expect_indices(*selected,{0,2});
    assert(write_f32(input.view(),Shape{0},999));
    expect_values(selected->values,{3,2});
    assert(write_f32(sorted->values.view(),Shape{2},-10));
    expect_values(selected->values,{3,2});
    expect_indices(*sorted,{1,2,0});
    auto empty=top_k(input.view(),0,0,TopKMode::largest,0);
    assert(empty&&empty->indices.values.empty()&&empty->values.shape()==Shape{0});
}

void test_empty_and_errors() {
    auto empty = make_tensor({2, 0, 3}, {});
    auto along_empty = cx::tensor::sort(empty.view(), 1);
    assert(along_empty && along_empty->values.shape() == Shape({2, 0, 3}));
    assert(along_empty->indices.values.empty());
    auto other_axis = top_k(empty.view(), 2, 2);
    assert(other_axis && other_axis->values.shape() == Shape({2, 0, 2}));
    assert(other_axis->indices.values.empty());
    auto invalid_k = top_k(empty.view(), 1, 1);
    assert(!invalid_k && invalid_k.error().code == ErrorCode::bounds);
    auto scalar = make_tensor({}, {1});
    auto scalar_sort = cx::tensor::sort(scalar.view(), 0);
    assert(!scalar_sort && scalar_sort.error().code == ErrorCode::bounds);
    auto bytes = Tensor::allocate(DType::u8, {2});
    assert(bytes);
    auto wrong_type = top_k(bytes->view(), 0, 1);
    assert(!wrong_type && wrong_type.error().code == ErrorCode::dtype);
    auto input = make_tensor({2}, {2, 1});
    auto invalid_order = cx::tensor::sort(input.view(), 0, static_cast<SortOrder>(99));
    assert(!invalid_order && invalid_order.error().code == ErrorCode::unsupported);
    auto invalid_mode = top_k(input.view(), 0, 1, static_cast<TopKMode>(99));
    assert(!invalid_mode && invalid_mode.error().code == ErrorCode::unsupported);
    TensorView short_view = static_cast<TensorView>(input.view());
    short_view.layout.shape[0] = 100;
    auto invalid_view = cx::tensor::sort(short_view, 0);
    assert(!invalid_view && invalid_view.error().code == ErrorCode::bounds);
}

} // namespace

int main() {
    test_axes();
    test_top_k();
    test_strided_view();
    test_nan_and_ties();
    test_empty_and_errors();
    test_owned_result_budget();
}
