// SPDX-License-Identifier: Apache-2.0
#include "cx/tensor/compare.hpp"
#include <cassert>
#include <array>
#include <cmath>
#include <limits>

// Native comparison and classification executable fixtures.
namespace {
using namespace cx::tensor;
void comparison_fixture() {
    const std::array<float,2> av{1,3};
    const std::array<float,3> bv{2,3,4};
    auto a = Tensor::from_bytes(DType::f32, {2, 1}, std::as_bytes(std::span{av}));
    auto b = Tensor::from_bytes(DType::f32, {1, 3}, std::as_bytes(std::span{bv}));
    assert(a && b);
    auto result = compare(CompareOp::lt, a->view(), b->view());
    assert(result && result->dtype() == DType::u8 && result->shape() == Shape({2, 3}));
    auto bytes = result->view().storage;
    assert(std::to_integer<unsigned>(bytes[0]) == 1 && std::to_integer<unsigned>(bytes[1]) == 1);
    assert(std::to_integer<unsigned>(bytes[2]) == 1 && std::to_integer<unsigned>(bytes[3]) == 0);
    assert(std::to_integer<unsigned>(bytes[4]) == 0 && std::to_integer<unsigned>(bytes[5]) == 1);
}
void unordered_and_classification_fixture() {
    const std::array<float, 3> values{std::numeric_limits<float>::quiet_NaN(), INFINITY, 2.0f};
    auto input = Tensor::from_bytes(DType::f32, {3}, std::as_bytes(std::span{values}));
    assert(input);
    const std::array<float,1> scalar_value{2};
    auto scalar = Tensor::from_bytes(DType::f32, {}, std::as_bytes(std::span{scalar_value}));
    assert(scalar);
    auto neq = compare(CompareOp::ne, input->view(), scalar->view());
    auto eq = compare(CompareOp::eq, input->view(), scalar->view());
    auto finite = isfinite(input->view());
    auto nan = isnan(input->view());
    assert(neq && eq && finite && nan);
    assert(std::to_integer<unsigned>(neq->view().storage[0]) == 1);
    assert(std::to_integer<unsigned>(eq->view().storage[0]) == 0);
    assert(std::to_integer<unsigned>(finite->view().storage[0]) == 0);
    assert(std::to_integer<unsigned>(finite->view().storage[1]) == 0);
    assert(std::to_integer<unsigned>(nan->view().storage[0]) == 1);
}
} // namespace

int main(){comparison_fixture();unordered_and_classification_fixture();}
