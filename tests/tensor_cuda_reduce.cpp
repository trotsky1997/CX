// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/cuda_reduce.hpp>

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
    else assert(*value == expected);
}

int main() {
    const std::array<float, 6> data{1, 2, 3, 4, 5, 6};
    auto input = Tensor::from_bytes(DType::f32, Shape{2, 3},
        cx::Bytes{reinterpret_cast<const std::byte*>(data.data()), sizeof(data)});
    assert(input);
    const std::array<std::size_t, 2> permutation{1, 0};
    auto transposed_layout = transpose(input->layout(), permutation);
    assert(transposed_layout);
    TensorView transposed{*transposed_layout, input->view().storage};

    auto probe = cuda_reduce(transposed, ReduceOp::sum, 1);
    if (!probe) {
        const auto& message = probe.error().message;
        if (probe.error().code == ErrorCode::device &&
            (message.find("no CUDA device available") != std::string::npos ||
             message.find("cudaGetDeviceCount") != std::string::npos)) {
            std::cout << "SKIP: " << message << '\n';
            return 77;
        }
        std::cerr << "CUDA reduction failed: " << message << '\n';
        return 1;
    }
    assert((probe->shape() == Shape{3}));
    expect_value(probe->view(), {0}, 5);
    expect_value(probe->view(), {1}, 7);
    expect_value(probe->view(), {2}, 9);

    auto mean = cuda_reduce(transposed, ReduceOp::mean, 0, true);
    assert(mean && (mean->shape() == Shape{1, 2}));
    expect_value(mean->view(), {0, 0}, 2);
    expect_value(mean->view(), {0, 1}, 5);
    auto maximum = cuda_reduce(transposed, ReduceOp::maximum, 0);
    auto minimum = cuda_reduce(transposed, ReduceOp::minimum, 0);
    assert(maximum && minimum);
    expect_value(maximum->view(), {0}, 3);
    expect_value(maximum->view(), {1}, 6);
    expect_value(minimum->view(), {0}, 1);
    expect_value(minimum->view(), {1}, 4);
    auto total = cuda_reduce(transposed, ReduceOp::sum);
    assert(total && total->shape().empty());
    expect_value(total->view(), {}, 21);
    auto retained = cuda_reduce(transposed, ReduceOp::sum, std::nullopt, true);
    assert(retained && (retained->shape() == Shape{1, 1}));
    expect_value(retained->view(), {0, 0}, 21);

    const float inf = std::numeric_limits<float>::infinity();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const std::array<float, 6> special{1e8f, 1, -1e8f, inf, -inf, nan};
    auto special_input = Tensor::from_bytes(DType::f32, Shape{2, 3},
        cx::Bytes{reinterpret_cast<const std::byte*>(special.data()), sizeof(special)});
    assert(special_input);
    for (auto op : {ReduceOp::sum, ReduceOp::mean, ReduceOp::maximum, ReduceOp::minimum}) {
        auto result = cuda_reduce(special_input->view(), op, 1);
        assert(result);
        expect_value(result->view(), {1}, nan);
        if (op == ReduceOp::sum) expect_value(result->view(), {0}, 1);
        if (op == ReduceOp::maximum) expect_value(result->view(), {0}, 1e8f);
        if (op == ReduceOp::minimum) expect_value(result->view(), {0}, -1e8f);
    }
    const std::array<float, 2> infinities{inf, -inf};
    auto inf_input = Tensor::from_bytes(DType::f32, Shape{2},
        cx::Bytes{reinterpret_cast<const std::byte*>(infinities.data()), sizeof(infinities)});
    assert(inf_input);
    auto inf_sum = cuda_reduce(inf_input->view(), ReduceOp::sum);
    assert(inf_sum);
    expect_value(inf_sum->view(), {}, nan);

    auto empty = Tensor::allocate(DType::f32, Shape{2, 0, 3});
    assert(empty);
    auto zeros = cuda_reduce(empty->view(), ReduceOp::sum, 1);
    assert(zeros && (zeros->shape() == Shape{2, 3}));
    for (std::size_t i = 0; i < 2; ++i)
        for (std::size_t j = 0; j < 3; ++j) expect_value(zeros->view(), {i, j}, 0);
    for (auto op : {ReduceOp::mean, ReduceOp::maximum, ReduceOp::minimum}) {
        auto invalid = cuda_reduce(empty->view(), op, 1);
        assert(!invalid && invalid.error().code == ErrorCode::invalid_shape);
        auto no_groups = cuda_reduce(empty->view(), op, 0);
        assert(no_groups && (no_groups->shape() == Shape{0, 3}));
    }
    auto empty_total = cuda_reduce(empty->view(), ReduceOp::sum);
    assert(empty_total);
    expect_value(empty_total->view(), {}, 0);
    auto invalid_axis = cuda_reduce(input->view(), ReduceOp::sum, 2);
    assert(!invalid_axis && invalid_axis.error().code == ErrorCode::invalid_axis);
    auto scalar = Tensor::from_bytes(DType::f32, {},
        cx::Bytes{reinterpret_cast<const std::byte*>(data.data()), sizeof(float)});
    assert(scalar);
    auto scalar_result = cuda_reduce(scalar->view(), ReduceOp::mean);
    assert(scalar_result && scalar_result->shape().empty());
    expect_value(scalar_result->view(), {}, 1);
    return 0;
}
