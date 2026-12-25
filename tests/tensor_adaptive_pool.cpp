// SPDX-License-Identifier: Apache-2.0
#include "cx/tensor/adaptive_pool.hpp"

#include <cassert>
#include <cmath>
#include <cstddef>
#include <limits>
#include <cstdio>
#include <array>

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
    const float expected_average[2][2] = {{3.0f, 4.0f}, {6.0f, 7.0f}};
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

    const float hi=std::numeric_limits<float>::max();
    auto source=Tensor::allocate(DType::f32,{1,1,1,3});assert(source);
    assert(write_f32(source->view(),Shape{0,0,0,0},hi));
    assert(write_f32(source->view(),Shape{0,0,0,1},1));
    assert(write_f32(source->view(),Shape{0,0,0,2},-hi));
    auto residual=average_adaptive_pool2d(source->view(),1,1);
    assert(residual&&*read_f32(residual->view(),Shape{0,0,0,0})==1.f/3);
    auto same_max=source->view();
    assert(write_f32(same_max,Shape{0,0,0,1},hi));
    assert(write_f32(same_max,Shape{0,0,0,2},hi));
    auto large_mean=average_adaptive_pool2d(source->view(),1,1);
    assert(large_mean&&*read_f32(large_mean->view(),Shape{0,0,0,0})==hi);
    // Actual singleton upsample uses three overlapping adaptive windows.
    auto singleton=Tensor::allocate(DType::f32,{1,1,1,1});assert(singleton);
    assert(write_f32(singleton->view(),Shape{0,0,0,0},7));
    auto forward_average=average_adaptive_pool2d(singleton->view(),1,3);
    auto forward_maximum=max_adaptive_pool2d(singleton->view(),1,3);
    assert(forward_average&&forward_maximum);
    assert(*read_f32(forward_average->view(),Shape{0,0,0,1})==7);
    assert(*read_f32(forward_maximum->view(),Shape{0,0,0,1})==7);
    auto seed_backing=Tensor::allocate(DType::f32,{1,1,1,6});assert(seed_backing);
    const std::array<float,6> weights{hi,99,1,99,-hi,99};
    for(std::size_t i=0;i<weights.size();++i)
        assert(write_f32(seed_backing->view(),Shape{0,0,0,i},weights[i]));
    TensorView seed=seed_backing->view();seed.layout.shape[3]=3;seed.layout.strides[3]*=2;
    auto avg_grad=average_adaptive_pool2d_backward(singleton->view(),seed,1,3);
    auto max_grad=max_adaptive_pool2d_backward(singleton->view(),seed,1,3);
    assert(avg_grad&&max_grad);
    assert(*read_f32(avg_grad->view(),Shape{0,0,0,0})==1);
    assert(*read_f32(max_grad->view(),Shape{0,0,0,0})==1);
    assert(avg_grad->view().storage.data()!=seed.storage.data());
    assert(max_grad->view().storage.data()!=seed.storage.data());
    assert(write_f32(seed_backing->view(),Shape{0,0,0,2},99));
    assert(*read_f32(avg_grad->view(),Shape{0,0,0,0})==1);
    assert(*read_f32(max_grad->view(),Shape{0,0,0,0})==1);
    std::stop_source stop;stop.request_stop();
    auto cancelled=average_adaptive_pool2d_backward(singleton->view(),seed,1,3,stop.get_token());
    assert(!cancelled&&cancelled.error().code==ErrorCode::cancelled);
    std::puts("instrumentation: actual overlapping adaptive max/average forward/backward windows retain residual and independent owned gradients");
    return 0;
}
