// SPDX-License-Identifier: Apache-2.0
#include "cx/tensor/masked_mse_loss.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <utility>

namespace {
using namespace cx::tensor;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

Tensor make_tensor(const Shape& shape, std::span<const float> values) {
    auto tensor = Tensor::zeros(DType::f32, shape);
    require(tensor.has_value(), "Tensor allocation failed");
    for (std::size_t i = 0; i < values.size(); ++i) {
        auto status = write_f32(tensor->view(), index_from_linear(shape, i), values[i]);
        require(status.has_value(), "Tensor write failed");
    }
    return std::move(*tensor);
}

void check_gradient(TensorView gradient, std::span<const float> expected) {
    for (std::size_t i = 0; i < expected.size(); ++i) {
        auto value = read_f32(gradient, index_from_linear(gradient.layout.shape, i));
        require(value.has_value() && std::abs(*value - expected[i]) < 1e-6f,
                "Unexpected gradient");
    }
}

void test_excluded_rows() {
    const Shape shape{3, 2};
    const std::array<float, 6> p{2, -2, 100, -100, 4, 0};
    const std::array<float, 6> t{0, 0, 0, 0, 2, 0};
    const std::array<std::uint8_t, 6> mask{1, 1, 0, 0, 1, 1};
    auto prediction = make_tensor(shape, p);
    auto target = make_tensor(shape, t);
    auto result = masked_mean_squared_error(prediction.view(), target.view(), mask);
    require(result.has_value(), "Masked MSE failed");
    require(std::abs(result->value - 3.0f) < 1e-6f, "Unexpected masked mean");
    const std::array<float, 6> expected{1, -1, 0, 0, 1, 0};
    check_gradient(result->gradient.view(), expected);

    auto mask_tensor = make_tensor(shape, std::array<float, 6>{1, 1, 0, 0, 1, 1});
    auto tensor_result = masked_mean_squared_error(prediction.view(), target.view(), mask_tensor.view());
    require(tensor_result.has_value() && tensor_result->value == result->value, "Tensor mask mismatch");
    check_gradient(tensor_result->gradient.view(), expected);

    const std::array<bool, 6> bool_mask{true, true, false, false, true, true};
    auto bool_result = masked_mean_squared_error(prediction.view(), target.view(), bool_mask);
    require(bool_result.has_value() && bool_result->value == result->value, "Bool mask mismatch");
    check_gradient(bool_result->gradient.view(), expected);
}

void test_invalid_shapes_and_masks() {
    const std::array<float, 4> values{1, 2, 3, 4};
    auto prediction = make_tensor(Shape{2, 2}, values);
    auto target = make_tensor(Shape{4}, values);
    const std::array<std::uint8_t, 4> mask{1, 1, 1, 1};
    require(!masked_mean_squared_error(prediction.view(), target.view(), mask), "Accepted unequal shapes");
    auto matching_target = make_tensor(Shape{2, 2}, values);
    require(!masked_mean_squared_error(prediction.view(), matching_target.view(), target.view()),
            "Accepted unequal mask shape");
    const std::array<std::uint8_t, 3> short_mask{1, 1, 1};
    require(!masked_mean_squared_error(prediction.view(), matching_target.view(), short_mask),
            "Accepted short mask");
    const std::array<std::uint8_t, 4> invalid_mask{1, 0, 2, 1};
    require(!masked_mean_squared_error(prediction.view(), matching_target.view(), invalid_mask),
            "Accepted invalid mask value");
}

void test_empty_and_nonfinite() {
    const Shape shape{2};
    auto prediction = make_tensor(shape, std::array<float, 2>{1, 2});
    auto target = make_tensor(shape, std::array<float, 2>{0, 0});
    const std::array<std::uint8_t, 2> mask{0, 0};
    require(!masked_mean_squared_error(prediction.view(), target.view(), mask), "Accepted empty reduction");
    MeanLossOptions options;
    options.empty_policy = EmptyLossPolicy::zero;
    auto result = masked_mean_squared_error(prediction.view(), target.view(), mask, options);
    require(result.has_value() && result->value == 0.0f, "Zero reduction failed");
    check_gradient(result->gradient.view(), std::array<float, 2>{0, 0});
    auto invalid = make_tensor(shape, std::array<float, 2>{1, std::numeric_limits<float>::infinity()});
    require(!masked_mean_squared_error(invalid.view(), target.view(), mask, options),
            "Accepted excluded nonfinite input");
}
} // namespace

int main() {
    test_excluded_rows();
    test_invalid_shapes_and_masks();
    test_empty_and_nonfinite();
}
