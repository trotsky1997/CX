// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/cuda_norm.hpp>
#include <cx/tensor/nn.hpp>

#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>

using namespace cx::tensor;

static void expect_value(TensorView view, const Shape& index, float expected) {
    auto value = read_f32(view, index);
    assert(value);
    if (std::isnan(expected)) assert(std::isnan(*value));
    else if (std::isinf(expected)) assert(*value == expected);
    else assert(std::abs(*value - expected) <= 2e-5f * (1.0f + std::abs(expected)));
}

static void compare(TensorView input, std::size_t axis, float epsilon) {
    auto layer = cuda_layer_norm(input, axis, epsilon);
    auto rms = cuda_rms_norm(input, axis, epsilon);
    auto cpu_layer = layer_norm(input, axis, epsilon);
    auto cpu_rms = rms_norm(input, axis, epsilon);
    assert(layer && rms && cpu_layer && cpu_rms);
    assert(layer->shape() == input.layout.shape && rms->shape() == input.layout.shape);
    assert(layer->dtype() == DType::f32 && rms->dtype() == DType::f32);
    auto count = elements(input.layout.shape);
    assert(count);
    for (std::size_t i = 0; i < *count; ++i) {
        const auto index = index_from_linear(input.layout.shape, i);
        auto a = read_f32(cpu_layer->view(), index);
        auto b = read_f32(cpu_rms->view(), index);
        assert(a && b);
        expect_value(layer->view(), index, *a);
        expect_value(rms->view(), index, *b);
    }
}

int main() {
    const std::array<float, 6> data{1, 2, 3, 4, 5, 6};
    auto input = Tensor::from_bytes(DType::f32, Shape{2, 3},
        cx::Bytes{reinterpret_cast<const std::byte*>(data.data()), sizeof(data)});
    assert(input);
    auto bad_axis = cuda_layer_norm(input->view(), 2, 0);
    assert(!bad_axis && bad_axis.error().code == ErrorCode::invalid_axis);
    for (float epsilon : {-1.0f, std::numeric_limits<float>::infinity(),
                          std::numeric_limits<float>::quiet_NaN()}) {
        auto a = cuda_layer_norm(input->view(), 0, epsilon);
        auto b = cuda_rms_norm(input->view(), 1, epsilon);
        assert(!a && a.error().code == ErrorCode::invalid_data);
        assert(!b && b.error().code == ErrorCode::invalid_data);
    }
    auto scalar = Tensor::from_bytes(DType::f32, {},
        cx::Bytes{reinterpret_cast<const std::byte*>(data.data()), sizeof(float)});
    assert(scalar);
    auto scalar_axis = cuda_rms_norm(scalar->view(), 0, 0);
    assert(!scalar_axis && scalar_axis.error().code == ErrorCode::invalid_axis);
    auto empty = Tensor::allocate(DType::f32, Shape{2, 0, 3});
    assert(empty);
    auto empty_layer = cuda_layer_norm(empty->view(), 1, 0);
    auto empty_rms = cuda_rms_norm(empty->view(), 0, 0);
    assert(empty_layer && empty_rms);
    assert((empty_layer->shape() == Shape{2, 0, 3}));
    assert(empty_rms->shape() == empty->shape());

    auto probe = cuda_layer_norm(input->view(), 1, 0);
    if (!probe) {
        const auto& message = probe.error().message;
        if (probe.error().code == ErrorCode::device &&
            (message.find("no CUDA device available") != std::string::npos ||
             message.find("cudaGetDeviceCount") != std::string::npos)) {
            std::cout << "SKIP: " << message << '\n';
            return 77;
        }
        std::cerr << "CUDA normalization failed: " << message << '\n';
        return 1;
    }
    const float scale = std::sqrt(1.5f);
    for (std::size_t row = 0; row < 2; ++row) {
        expect_value(probe->view(), {row, 0}, -scale);
        expect_value(probe->view(), {row, 1}, 0);
        expect_value(probe->view(), {row, 2}, scale);
    }
    auto rms = cuda_rms_norm(input->view(), 1, 0);
    assert(rms);
    for (std::size_t col = 0; col < 3; ++col) {
        expect_value(rms->view(), {0, col}, data[col] / std::sqrt(14.0f / 3));
        expect_value(rms->view(), {1, col}, data[3 + col] / std::sqrt(77.0f / 3));
    }
    for (std::size_t axis = 0; axis < 2; ++axis) compare(input->view(), axis, 1e-5f);
    const std::array<std::size_t, 2> permutation{1, 0};
    auto layout = transpose(input->layout(), permutation);
    assert(layout);
    TensorView transposed{*layout, input->view().storage};
    for (std::size_t axis = 0; axis < 2; ++axis) compare(transposed, axis, 0.25f);

    const std::array<float, 6> special{10000000, 10000001, 10000002,
        0, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()};
    auto special_input = Tensor::from_bytes(DType::f32, Shape{2, 3},
        cx::Bytes{reinterpret_cast<const std::byte*>(special.data()), sizeof(special)});
    assert(special_input);
    compare(special_input->view(), 1, 0);
    const std::array<float, 2> zeros{0, 0};
    auto zero_input = Tensor::from_bytes(DType::f32, Shape{2},
        cx::Bytes{reinterpret_cast<const std::byte*>(zeros.data()), sizeof(zeros)});
    assert(zero_input);
    compare(zero_input->view(), 0, 0);
    compare(zero_input->view(), 0, 1e-5f);
    return 0;
}
