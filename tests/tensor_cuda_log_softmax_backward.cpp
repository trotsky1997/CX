// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/cuda_log_softmax_backward.hpp>
#include <cx/tensor/log_softmax.hpp>
#include <cx/tensor/log_softmax_backward.hpp>
#include <array>
#include <cmath>
#include <iostream>

using namespace cx::tensor;

int main() {
    auto devices = cuda_device_count();
    if (!devices || *devices == 0) {
        std::cout << "SKIP: CUDA device unavailable\n";
        return 77;
    }
    const Shape shape{2, 3, 2};
    auto x = Tensor::allocate(DType::f32, shape);
    auto gradient = Tensor::allocate(DType::f32, shape);
    auto stream = CudaStream::create();
    if (!x || !gradient || !stream) return 1;
    for (std::size_t i = 0; i < 12; ++i) {
        const auto index = index_from_linear(shape, i);
        if (!write_f32(x->view(), index, static_cast<float>(i) * 0.7f - 3.0f) ||
            !write_f32(gradient->view(), index, static_cast<float>(i % 5) - 2.0f))
            return 1;
    }
    auto dy = CudaTensor::from_view(gradient->view());
    if (!dy) return 1;
    for (auto axis : {std::size_t{0}, std::size_t{1}, std::size_t{2}}) {
        auto y = log_softmax(x->view(), axis);
        if (!y) return 1;
        auto device_y = CudaTensor::from_view(y->view());
        if (!device_y) return 1;
        auto expected = log_softmax_backward(y->view(), gradient->view(), axis);
        auto device_dx = cuda_log_softmax_backward(*device_y, *dy, axis, *stream);
        if (!expected || !device_dx || !stream->synchronize()) return 1;
        auto actual = device_dx->download();
        if (!actual || actual->view().shape() != shape) return 1;
        for (std::size_t i = 0; i < 12; ++i) {
            const auto index = index_from_linear(shape, i);
            auto a = read_f32(actual->view(), index);
            auto b = read_f32(expected->view(), index);
            if (!a || !b || !(std::abs(*a - *b) <= 3e-6f)) return 1;
        }
        if (cuda_log_softmax_backward(*device_y, *dy, 3, *stream)) return 1;
    }
    auto empty = CudaTensor::allocate(DType::f32, Shape{2, 0, 3});
    if (!empty) return 1;
    auto result = cuda_log_softmax_backward(*empty, *empty, 1, *stream);
    if (!result || result->shape() != Shape{2, 0, 3}) return 1;
    return 0;
}
