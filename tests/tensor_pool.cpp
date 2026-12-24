#include <cx/tensor/pool.hpp>
#include <array>
#include <cassert>
#include <cmath>
#include <limits>

using namespace cx::tensor;

int main() {
    auto input = Tensor::allocate(DType::f32, {1, 1, 3, 3});
    assert(input);
    auto view = input->view();
    const std::array<float, 9> values{1, 2, 3, 4, 5, 6, 7, 8, 9};
    for (std::size_t i = 0; i < values.size(); ++i) {
        const std::array<std::size_t, 4> index{0, 0, i / 3, i % 3};
        assert(write_f32(view, index, values[i]));
    }

    Pool2dOptions options;
    options.kernel_h = 2;
    options.kernel_w = 2;
    options.stride_h = 1;
    options.stride_w = 1;
    auto maxima = max_pool2d(input->view(), options);
    assert(maxima);
    assert((maxima->shape() == Shape{1, 1, 2, 2}));
    const std::array<float, 4> expected_max{5, 6, 8, 9};
    for (std::size_t i = 0; i < expected_max.size(); ++i) {
        const std::array<std::size_t, 4> index{0, 0, i / 2, i % 2};
        auto got = read_f32(maxima->view(), index);
        assert(got && *got == expected_max[i]);
    }

    options.padding_top = 1;
    options.padding_left = 1;
    auto averages = average_pool2d(input->view(), options);
    assert(averages);
    auto corner = read_f32(averages->view(), std::array<std::size_t, 4>{0, 0, 0, 0});
    assert(corner && *corner == 1.0f);
    options.count_include_pad = true;
    auto padded_averages = average_pool2d(input->view(), options);
    assert(padded_averages);
    corner = read_f32(padded_averages->view(), std::array<std::size_t, 4>{0, 0, 0, 0});
    assert(corner && *corner == 0.25f);

    auto bad_rank = pool2d_shape({1, 3, 4}, Pool2dOptions{});
    assert(!bad_rank && bad_rank.error().code == ErrorCode::invalid_shape);
    Pool2dOptions bad_kernel;
    bad_kernel.kernel_h = 0;
    auto bad_window = max_pool2d(input->view(), bad_kernel);
    assert(!bad_window && bad_window.error().code == ErrorCode::invalid_shape);
    Pool2dOptions empty_window;
    empty_window.kernel_h = 1;
    empty_window.kernel_w = 1;
    empty_window.padding_left = 3;
    auto no_samples = pool2d_shape({1, 1, 1, 1}, empty_window);
    assert(!no_samples && no_samples.error().code == ErrorCode::invalid_shape);

    auto wrong_dtype = Tensor::allocate(DType::f64, {1, 1, 1, 1});
    if (wrong_dtype) {
        auto rejected = max_pool2d(wrong_dtype->view(), Pool2dOptions{});
        assert(!rejected && rejected.error().code == ErrorCode::dtype);
    }
}
