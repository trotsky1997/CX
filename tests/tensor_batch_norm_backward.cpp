// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/batch_norm_backward.hpp>

#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <span>

using namespace cx::tensor;

namespace {

Tensor make_tensor(Shape shape, std::span<const float> values) {
    auto result = Tensor::allocate(DType::f32, std::move(shape));
    assert(result);
    std::size_t linear = 0;
    for (std::size_t i = 0; i < result->shape().empty() ? 0 : values.size(); ++i) {
        auto index = index_from_linear(result->shape(), linear++);
        auto written = write_f32(result->view(), index, values[i]);
        assert(written);
    }
    return std::move(*result);
}

void near(float actual, float expected) {
    assert(std::abs(actual - expected) < 1e-5f);
}

void training_backward_small_tensor() {
    const std::array<float, 4> xv{1.0f, 3.0f, 2.0f, 6.0f};
    const std::array<float, 4> dyv{1.0f, 2.0f, 3.0f, 4.0f};
    const std::array<float, 2> gv{2.0f, 0.5f};
    auto x = make_tensor({2, 2}, xv);
    auto dy = make_tensor({2, 2}, dyv);
    auto gamma = make_tensor({2}, gv);
    auto result = batch_norm_training_backward(x.view(), dy.view(), gamma.view(), 0.0f, 1);
    assert(result);
    const std::array<float, 4> expected_dx{-1.0f, -0.5f, 1.0f, 0.5f};
    const std::array<float, 2> expected_dg{1.0f, 1.0f};
    const std::array<float, 2> expected_db{4.0f, 6.0f};
    for (std::size_t i = 0; i < expected_dx.size(); ++i) {
        auto index = index_from_linear(result->input_gradient.shape(), i);
        auto got = read_f32(result->input_gradient.view(), index);
        assert(got); near(*got, expected_dx[i]);
    }
    for (std::size_t i = 0; i < 2; ++i) {
        const std::size_t index[] = {i};
        auto dg = read_f32(result->scale_gradient.view(), index);
        auto db = read_f32(result->bias_gradient.view(), index);
        assert(dg && db); near(*dg, expected_dg[i]); near(*db, expected_db[i]);
    }
}

void inference_backward_small_tensor() {
    const std::array<float, 4> xv{0.0f, 2.0f, 4.0f, 6.0f};
    const std::array<float, 4> dyv{1.0f, 2.0f, 3.0f, 4.0f};
    const std::array<float, 2> gv{2.0f, 3.0f};
    const std::array<float, 2> mv{1.0f, 2.0f};
    const std::array<float, 2> vv{4.0f, 9.0f};
    auto x = make_tensor({2, 2}, xv);
    auto dy = make_tensor({2, 2}, dyv);
    auto gamma = make_tensor({2}, gv);
    auto mean = make_tensor({2}, mv);
    auto variance = make_tensor({2}, vv);
    auto result = batch_norm_inference_backward(x.view(), dy.view(), gamma.view(),
                                                mean.view(), variance.view(), 0.0f, 1);
    assert(result);
    const std::array<float, 4> expected_dx{1.0f, 2.0f, 3.0f, 4.0f};
    const std::array<float, 2> expected_dg{1.0f, 4.0f / 3.0f};
    const std::array<float, 2> expected_db{4.0f, 6.0f};
    for (std::size_t i = 0; i < expected_dx.size(); ++i) {
        auto index = index_from_linear(result->input_gradient.shape(), i);
        auto got = read_f32(result->input_gradient.view(), index);
        assert(got); near(*got, expected_dx[i]);
    }
    for (std::size_t i = 0; i < 2; ++i) {
        const std::size_t index[] = {i};
        auto dg = read_f32(result->scale_gradient.view(), index);
        auto db = read_f32(result->bias_gradient.view(), index);
        assert(dg && db); near(*dg, expected_dg[i]); near(*db, expected_db[i]);
    }
}

} // namespace

int main() {
    training_backward_small_tensor();
    inference_backward_small_tensor();
}
