// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/cuda_softmax.hpp>

#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
#include <string>

using namespace cx::tensor;

static void expect_value(TensorView view, const Shape& index, float expected) {
    auto value = read_f32(view, index);
    assert(value && std::abs(*value - expected) < 1e-6f);
}

int main() {
    const std::array<float, 12> data{0, 0, 0, 0, 1, 2, 3, 4, 0, 0, 0, 0};
    auto input = Tensor::from_bytes(DType::f32, Shape{2, 3, 2},
        cx::Bytes{reinterpret_cast<const std::byte*>(data.data()), sizeof(data)});
    assert(input);

    auto probe = cuda_softmax(input->view(), 1);
    if (!probe) {
        const auto& message = probe.error().message;
        if (probe.error().code == ErrorCode::device &&
            (message.find("no CUDA device available") != std::string::npos ||
             message.find("cudaGetDeviceCount") != std::string::npos)) {
            std::cout << "SKIP: " << message << '\n';
            return 77;
        }
        std::cerr << "CUDA softmax failed: " << message << '\n';
        return 1;
    }
    const float p0 = 1.0f / 3.0f;
    for (std::size_t i = 0; i < 2; ++i) {
        expect_value(probe->view(), {i, 0, 0}, p0);
        expect_value(probe->view(), {i, 1, 0}, p0);
        expect_value(probe->view(), {i, 2, 0}, p0);
    }
    const float e1 = std::exp(1.0f), e2 = std::exp(2.0f), e3 = std::exp(3.0f);
    const float sum = 1.0f + e1 + e2;
    expect_value(probe->view(), {1, 0, 1}, 1.0f / sum);
    expect_value(probe->view(), {1, 1, 1}, e1 / sum);
    expect_value(probe->view(), {1, 2, 1}, e2 / sum);

    auto axis0 = cuda_softmax(input->view(), 0);
    auto axis2 = cuda_softmax(input->view(), 2);
    assert(axis0 && axis2);
    expect_value(axis0->view(), {0, 1, 1}, 1.0f / (1.0f + e3));
    expect_value(axis0->view(), {1, 1, 1}, e3 / (1.0f + e3));
    expect_value(axis2->view(), {0, 1, 0}, 0.5f);
    expect_value(axis2->view(), {0, 1, 1}, 0.5f);

    auto invalid_axis = cuda_softmax(input->view(), 3);
    assert(!invalid_axis && invalid_axis.error().code == ErrorCode::invalid_axis);
    auto empty = Tensor::allocate(DType::f32, Shape{2, 0, 3});
    assert(empty);
    auto empty_result = cuda_softmax(empty->view(), 1);
    assert(empty_result && empty_result->shape() == empty->shape());
    return 0;
}
