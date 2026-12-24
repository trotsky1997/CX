// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/repeat.hpp>
#include <array>
#include <cassert>
#include <cstring>
#include <limits>
#include <span>
#include <utility>

using namespace cx::tensor;

namespace {

template<class T>
void put(Tensor& tensor, const Shape& index, T value) {
    auto view = tensor.view();
    auto offset = locate(view.layout, index, view.storage.size());
    assert(offset);
    std::memcpy(view.storage.data() + *offset, &value, sizeof(value));
}

template<class T>
T get(TensorView view, const Shape& index) {
    auto offset = locate(view.layout, index, view.storage.size());
    assert(offset);
    T value{};
    std::memcpy(&value, view.storage.data() + *offset, sizeof(value));
    return value;
}

TensorView borrowed(const Tensor& tensor) { return tensor.view(); }

template<class T>
void expect_error(const Result<T>& result, ErrorCode code) {
    assert(!result);
    assert(result.error().code == code);
}

void test_tile_strides() {
    auto base = Tensor::allocate(DType::i64, {3, 4});
    assert(base);
    for (std::size_t r = 0; r < 3; ++r)
        for (std::size_t c = 0; c < 4; ++c)
            put(*base, {r, c}, std::int64_t(10 * r + c));
    auto sliced = slice(base->layout(), 1, 1, 4, 2);
    assert(sliced);
    const std::array<std::size_t, 2> permutation{1, 0};
    auto transposed = transpose(*sliced, permutation);
    assert(transposed);
    TensorView input{*transposed, borrowed(*base).storage};
    assert((input.shape() == Shape{2, 3}));
    auto output = tile(input, {2, 3});
    assert(output);
    assert(output->dtype() == DType::i64);
    assert((output->shape() == Shape{4, 9}));
    assert(is_contiguous(output->layout()));
    for (std::size_t r = 0; r < 4; ++r)
        for (std::size_t c = 0; c < 9; ++c)
            assert(get<std::int64_t>(borrowed(*output), {r, c}) ==
                   std::int64_t(10 * (c % 3) + 1 + 2 * (r % 2)));
    put(*base, {0, 1}, std::int64_t(-1));
    assert(get<std::int64_t>(borrowed(*output), {0, 0}) == 1);
}

void test_interleave_strides() {
    auto base = Tensor::allocate(DType::u8, {3, 4});
    assert(base);
    for (std::size_t r = 0; r < 3; ++r)
        for (std::size_t c = 0; c < 4; ++c)
            put(*base, {r, c}, std::uint8_t(10 * r + c));
    auto sliced = slice(base->layout(), 1, 1, 4, 2);
    assert(sliced);
    const std::array<std::size_t, 2> permutation{1, 0};
    auto transposed = transpose(*sliced, permutation);
    assert(transposed);
    TensorView input{*transposed, borrowed(*base).storage};
    const std::array<std::size_t, 3> counts{2, 0, 1};
    auto output = repeat_interleave(input, 1, counts);
    assert(output);
    assert((output->shape() == Shape{2, 3}));
    assert(output->dtype() == DType::u8);
    assert(is_contiguous(output->layout()));
    const std::array<std::size_t, 3> source_columns{0, 0, 2};
    for (std::size_t r = 0; r < 2; ++r)
        for (std::size_t c = 0; c < 3; ++c)
            assert(get<std::uint8_t>(borrowed(*output), {r, c}) ==
                   10 * source_columns[c] + 1 + 2 * r);
    auto uniform = repeat_interleave(input, 0, std::size_t{2});
    assert(uniform);
    assert((uniform->shape() == Shape{4, 3}));
    for (std::size_t r = 0; r < 4; ++r)
        for (std::size_t c = 0; c < 3; ++c)
            assert(get<std::uint8_t>(borrowed(*uniform), {r, c}) == 10 * c + 1 + 2 * (r / 2));
    const std::array<std::size_t, 3> all_zero{0, 0, 0};
    auto empty = repeat_interleave(input, 1, all_zero, 0);
    assert(empty);
    assert((empty->shape() == Shape{2, 0}));
    auto zero = repeat_interleave(input, 0, std::size_t{0}, 0);
    assert(zero);
    assert((zero->shape() == Shape{0, 3}));
}

void test_scalar_and_empty() {
    auto scalar = Tensor::allocate(DType::f16, {});
    assert(scalar);
    const std::uint16_t bits = 0x7e35;
    put(*scalar, {}, bits);
    auto copy = tile(borrowed(*scalar), {});
    assert(copy);
    assert(copy->shape().empty());
    assert(get<std::uint16_t>(borrowed(*copy), {}) == bits);
    expect_error(repeat_interleave(borrowed(*scalar), 0, std::size_t{1}), ErrorCode::invalid_axis);
    auto base = Tensor::allocate(DType::bf16, {2, 3});
    assert(base);
    auto tiled = tile(borrowed(*base), {0, 4}, 0);
    assert(tiled);
    assert((tiled->shape() == Shape{0, 12}));
    auto empty_input = Tensor::allocate(DType::i8, {2, 0, 3});
    assert(empty_input);
    auto empty_tile = tile(borrowed(*empty_input), {3, 5, 2}, 0);
    assert(empty_tile);
    assert((empty_tile->shape() == Shape{6, 0, 6}));
    const std::array<std::size_t, 0> no_counts{};
    auto empty_repeat = repeat_interleave(borrowed(*empty_input), 1, no_counts, 0);
    assert(empty_repeat);
    assert((empty_repeat->shape() == Shape{2, 0, 3}));
}

void test_errors() {
    auto base = Tensor::allocate(DType::f32, {2, 3});
    assert(base);
    auto input = borrowed(*base);
    expect_error(tile(input, {2}), ErrorCode::invalid_shape);
    expect_error(repeat_interleave(input, 2, std::size_t{0}), ErrorCode::invalid_axis);
    const std::array<std::size_t, 2> wrong{1, 0};
    expect_error(repeat_interleave(input, 1, wrong), ErrorCode::incompatible_shape);
    const auto limit = std::numeric_limits<std::size_t>::max();
    expect_error(tile(input, {limit, 1}), ErrorCode::overflow);
    expect_error(repeat_interleave(input, 0, limit), ErrorCode::overflow);
    const std::array<std::size_t, 2> overflow{limit, 1};
    expect_error(repeat_interleave(input, 0, overflow), ErrorCode::overflow);
    assert(!tile(input, {2, 2}, 1));
    assert(!repeat_interleave(input, 1, std::size_t{2}, 1));
    auto invalid = input;
    invalid.layout.offset = input.storage.size();
    expect_error(tile(invalid, {1, 1}), ErrorCode::bounds);
    expect_error(repeat_interleave(invalid, 0, std::size_t{0}), ErrorCode::bounds);
}

} // namespace

int main() {
    test_tile_strides();
    test_interleave_strides();
    test_scalar_and_empty();
    test_errors();
}
