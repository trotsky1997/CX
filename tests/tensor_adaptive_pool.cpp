// SPDX-License-Identifier: Apache-2.0
#include "cx/tensor/adaptive_pool.hpp"

#include <cassert>
#include <cmath>
#include <cstddef>
#include <limits>

using namespace cx::tensor;

int main() {
    auto input_result = Tensor::allocate(DType::f32, Shape{1, 1, 3, 3});
    assert(input_result);
    Tensor input = std::move(*input_result);
    const float values[3][3] = {{1.0f, 2.0f, 3.0f},
                                {4.0f, 5.0f, 6.0f},
                                {7.0f, 8.0f, 9.0f}};
    for (std::size_t h = 0; h < 3; ++h) {
        for (std::size_t w = 0; w < 3; ++w) {
            const std::size_t index[] = {0, 0, h, w};
            assert(write_f32(input.view(), index, values[h][w]));
        }
    }

    auto shape = adaptive_pool2d_shape(input.shape(), 2, 2);
    assert(shape && *shape == Shape({1, 1, 2, 2}));
    auto average = average_adaptive_pool2d(input.view(), 2, 2);
    auto maximum = max_adaptive_pool2d(input.view(), 2, 2);
    assert(average && maximum);
    const float expected_average[2][2] = {{3.0f, 4.5f}, {7.5f, 9.0f}};
    const float expected_maximum[2][2] = {{5.0f, 6.0f}, {8.0f, 9.0f}};
    for (std::size_t h = 0; h < 2; ++h) {
        for (std::size_t w = 0; w < 2; ++w) {
            const std::size_t index[] = {0, 0, h, w};
            auto actual_average = read_f32(average->view(), index);
            auto actual_maximum = read_f32(maximum->view(), index);
            assert(actual_average && std::fabs(*actual_average - expected_average[h][w]) < 1e-6f);
            assert(actual_maximum && *actual_maximum == expected_maximum[h][w]);
        }
    }

    auto enlarged = average_adaptive_pool2d(input.view(), 4, 4);
    assert(enlarged && enlarged->shape() == Shape({1, 1, 4, 4}));
    const std::size_t corner[] = {0, 0, 0, 0};
    const std::size_t center[] = {0, 0, 1, 1};
    auto corner_value = read_f32(enlarged->view(), corner);
    auto center_value = read_f32(enlarged->view(), center);
    assert(corner_value && *corner_value == 1.0f);
    assert(center_value && std::fabs(*center_value - 3.0f) < 1e-6f);

    auto bad_shape = adaptive_pool2d_shape(input.shape(), 0, 2);
    assert(!bad_shape);

    auto nan_input_result = Tensor::allocate(DType::f32, Shape{1, 1, 1, 2});
    assert(nan_input_result);
    Tensor nan_input = std::move(*nan_input_result);
    const std::size_t first[] = {0, 0, 0, 0};
    const std::size_t second[] = {0, 0, 0, 1};
    assert(write_f32(nan_input.view(), first, 2.0f));
    assert(write_f32(nan_input.view(), second, std::numeric_limits<float>::quiet_NaN()));
    auto nan_max = max_adaptive_pool2d(nan_input.view(), 1, 1);
    assert(nan_max);
    auto nan_result = read_f32(nan_max->view(), first);
    assert(nan_result && std::isnan(*nan_result));
    return 0;
}
