// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/tensor.hpp>
#include <cx/tensor/ops.hpp>
#include <cx/tensor/matmul.hpp>
#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <array>
#include <cmath>
#include <iostream>
#include <utility>

namespace {
namespace t = cx::tensor;

// Keep indexing and error handling in the public CPU API.
t::Result<float> at(const t::Tensor& tensor, t::Shape index) {
    return t::read_f32(tensor.view(), index);
}

t::Result<void> put(t::Tensor& tensor, t::Shape index, float value) {
    return t::write_f32(tensor.view(), index, value);
}

CX_TEST("tensor_cpu", "allocation_and_copy") {
    auto tensor = t::Tensor::zeros(t::DType::f32, {2, 3});
    CX_REQUIRE(tensor);
    CX_CHECK(tensor->dtype() == t::DType::f32);
    CX_CHECK(tensor->shape() == (t::Shape{2, 3}));
    auto zero = at(*tensor, {1, 2});
    CX_REQUIRE(zero);
    CX_CHECK(*zero == 0.0f);
    CX_REQUIRE(put(*tensor, {1, 2}, 7.0f));
    auto copy = tensor->clone();
    CX_REQUIRE(copy);
    CX_REQUIRE(put(*tensor, {1, 2}, -4.0f));
    auto value = at(*copy, {1, 2});
    CX_REQUIRE(value);
    CX_CHECK(*value == 7.0f);
    auto original=at(*tensor,{1,2});
    CX_REQUIRE(original);
    CX_CHECK(*original == -4.0f);
    std::cout << "zero:" << *zero << ";copy:" << *value << ";original:" << *original << ";";
}

CX_TEST("tensor_cpu", "strided_view_and_owner_move") {
    auto tensor = t::Tensor::allocate(t::DType::f32, {2, 3});
    CX_REQUIRE(tensor);
    for (std::size_t i = 0; i < 2; ++i)
        for (std::size_t j = 0; j < 3; ++j)
            CX_REQUIRE(put(*tensor, {i, j}, static_cast<float>(i * 3 + j + 1)));

    auto original_view = std::as_const(*tensor).view();
    const std::array<std::size_t, 2> permutation{1, 0};
    auto layout = t::transpose(original_view.layout, permutation);
    CX_REQUIRE(layout);
    t::TensorView transposed{*layout, original_view.storage};
    CX_CHECK(transposed.shape() == (t::Shape{3, 2}));
    CX_CHECK(!t::is_contiguous(transposed.layout));

    // Moving the owner preserves the allocation while the new owner lives.
    t::Tensor owner = std::move(*tensor);
    auto view_value = t::read_f32(transposed, t::Shape{2, 1});
    CX_REQUIRE(view_value);
    CX_CHECK(*view_value == 6.0f);
    auto packed = t::pack(transposed);
    CX_REQUIRE(packed);
    CX_CHECK(t::is_contiguous(packed->layout()));
    CX_REQUIRE(put(owner, {1, 2}, 19.0f));
    auto borrowed = t::read_f32(transposed, t::Shape{2, 1});
    auto independent = at(*packed, {2, 1});
    CX_REQUIRE(borrowed);
    CX_REQUIRE(independent);
    CX_CHECK(*borrowed == 19.0f);
    CX_CHECK(*independent == 6.0f);
    std::cout << "before:" << *view_value << ";borrowed:" << *borrowed
              << ";packed:" << *independent << ";contiguous:"
              << t::is_contiguous(transposed.layout) << "," << t::is_contiguous(packed->layout()) << ";";
}

CX_TEST("tensor_cpu", "broadcast_add_and_scale") {
    auto matrix = t::Tensor::allocate(t::DType::f32, {2, 3});
    auto bias = t::Tensor::allocate(t::DType::f32, {3});
    CX_REQUIRE(matrix);
    CX_REQUIRE(bias);
    for (std::size_t i = 0; i < 2; ++i)
        for (std::size_t j = 0; j < 3; ++j)
            CX_REQUIRE(put(*matrix, {i, j}, static_cast<float>(i * 3 + j + 1)));
    for (std::size_t j = 0; j < 3; ++j)
        CX_REQUIRE(put(*bias, {j}, static_cast<float>(10 * (j + 1))));
    auto sum = t::binary(t::BinaryOp::add, std::as_const(*matrix).view(),
                         std::as_const(*bias).view());
    CX_REQUIRE(sum);
    CX_CHECK(sum->shape() == (t::Shape{2, 3}));
    auto scaled = t::scale(std::as_const(*sum).view(), 2.0f);
    CX_REQUIRE(scaled);
    const float expected[2][3] = {{22, 44, 66}, {28, 50, 72}};
    for (std::size_t i = 0; i < 2; ++i) {
        for (std::size_t j = 0; j < 3; ++j) {
            auto value = at(*scaled, {i, j});
            CX_REQUIRE(value);
            CX_CHECK(*value == expected[i][j]);
            std::cout << *value << ";";
        }
    }
}

CX_TEST("tensor_cpu", "matrix_multiplication") {
    auto a = t::Tensor::allocate(t::DType::f32, {2, 3});
    auto b = t::Tensor::allocate(t::DType::f32, {3, 2});
    CX_REQUIRE(a);
    CX_REQUIRE(b);
    for (std::size_t i = 0; i < 2; ++i)
        for (std::size_t j = 0; j < 3; ++j)
            CX_REQUIRE(put(*a, {i, j}, static_cast<float>(i * 3 + j + 1)));
    for (std::size_t i = 0; i < 3; ++i)
        for (std::size_t j = 0; j < 2; ++j)
            CX_REQUIRE(put(*b, {i, j}, static_cast<float>(i * 2 + j + 1)));
    auto product = t::matmul(std::as_const(*a).view(), std::as_const(*b).view());
    CX_REQUIRE(product);
    CX_CHECK(product->shape() == (t::Shape{2, 2}));
    const float expected[2][2] = {{22, 28}, {49, 64}};
    for (std::size_t i = 0; i < 2; ++i) {
        for (std::size_t j = 0; j < 2; ++j) {
            auto value = at(*product, {i, j});
            CX_REQUIRE(value);
            CX_CHECK(*value == expected[i][j]);
            std::cout << *value << ";";
        }
    }
}

CX_TEST("tensor_cpu", "batched_matmul_broadcast") {
    auto a = t::Tensor::allocate(t::DType::f32, {2, 1, 2, 2});
    auto b = t::Tensor::allocate(t::DType::f32, {1, 3, 2, 2});
    CX_REQUIRE(a);
    CX_REQUIRE(b);
    // Each batch contains a diagonal matrix with a distinct scale.
    for (std::size_t batch = 0; batch < 2; ++batch)
        for (std::size_t i = 0; i < 2; ++i)
            for (std::size_t j = 0; j < 2; ++j)
                CX_REQUIRE(put(*a, {batch, 0, i, j},
                    i == j ? static_cast<float>(batch + 1) : 0.0f));
    for (std::size_t batch = 0; batch < 3; ++batch)
        for (std::size_t i = 0; i < 2; ++i)
            for (std::size_t j = 0; j < 2; ++j)
                CX_REQUIRE(put(*b, {0, batch, i, j},
                    static_cast<float>((batch + 1) * (i * 2 + j + 1))));
    auto product = t::matmul(std::as_const(*a).view(), std::as_const(*b).view());
    CX_REQUIRE(product);
    CX_CHECK(product->shape() == (t::Shape{2, 3, 2, 2}));
    for (std::size_t x = 0; x < 2; ++x) {
        for (std::size_t y = 0; y < 3; ++y) {
            for (std::size_t i = 0; i < 2; ++i) {
                for (std::size_t j = 0; j < 2; ++j) {
                    auto value = at(*product, {x, y, i, j});
                    CX_REQUIRE(value);
                    CX_CHECK(*value == static_cast<float>((x + 1) * (y + 1) * (i * 2 + j + 1)));
                    std::cout << *value << ";";
                }
            }
        }
    }
}

CX_TEST("tensor_cpu", "incompatible_shapes_and_bounds") {
    auto a = t::Tensor::zeros(t::DType::f32, {2, 3});
    auto b = t::Tensor::zeros(t::DType::f32, {4, 2});
    CX_REQUIRE(a);
    CX_REQUIRE(b);
    auto sum = t::binary(t::BinaryOp::add, std::as_const(*a).view(),
                         std::as_const(*b).view());
    CX_CHECK(!sum);
    if (!sum) CX_CHECK(sum.error().code == t::ErrorCode::incompatible_shape);
    auto product = t::matmul(std::as_const(*a).view(), std::as_const(*b).view());
    CX_CHECK(!product);
    if (!product) CX_CHECK(product.error().code == t::ErrorCode::incompatible_shape);
    auto out_of_bounds = at(*a, {2, 0});
    CX_CHECK(!out_of_bounds);
    if (!out_of_bounds) CX_CHECK(out_of_bounds.error().code == t::ErrorCode::bounds);
    CX_REQUIRE(!sum && !product && !out_of_bounds);
    std::cout << "shape:" << (sum.error().code==t::ErrorCode::incompatible_shape)
              << "," << (product.error().code==t::ErrorCode::incompatible_shape)
              << ";bounds:" << (out_of_bounds.error().code==t::ErrorCode::bounds) << ";";
}

CX_TEST("tensor_cpu", "unary_and_ieee_division") {
    auto input = t::Tensor::allocate(t::DType::f32, {3});
    CX_REQUIRE(input);
    CX_REQUIRE(put(*input, {0}, -2.0f));
    CX_REQUIRE(put(*input, {1}, 0.0f));
    CX_REQUIRE(put(*input, {2}, 3.0f));
    auto relu = t::unary(t::UnaryOp::relu, std::as_const(*input).view());
    CX_REQUIRE(relu);
    const float expected[] = {0, 0, 3};
    for (std::size_t i = 0; i < 3; ++i) {
        auto value = at(*relu, {i});
        CX_REQUIRE(value);
        CX_CHECK(*value == expected[i]);
        std::cout << *value << ";";
    }
    auto zeros = t::full({3}, 0.0f);
    CX_REQUIRE(zeros);
    auto quotient = t::binary(t::BinaryOp::div, std::as_const(*input).view(),
                              std::as_const(*zeros).view());
    CX_REQUIRE(quotient);
    auto negative = at(*quotient, {0});
    auto invalid = at(*quotient, {1});
    auto positive = at(*quotient, {2});
    CX_REQUIRE(negative);
    CX_REQUIRE(invalid);
    CX_REQUIRE(positive);
    CX_CHECK(std::isinf(*negative) && std::signbit(*negative));
    CX_CHECK(std::isnan(*invalid));
    CX_CHECK(std::isinf(*positive) && !std::signbit(*positive));
    std::cout << "ieee:" << (std::isinf(*negative) && std::signbit(*negative))
              << "," << std::isnan(*invalid) << "," << (std::isinf(*positive) && !std::signbit(*positive)) << ";";
}

} // namespace

int main(int argc, char** argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
