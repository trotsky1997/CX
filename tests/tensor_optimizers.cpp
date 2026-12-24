// SPDX-License-Identifier: Apache-2.0
#include "cx/tensor/optimizers.hpp"

#include <cassert>
#include <cmath>
#include <limits>

using namespace cx::tensor;

namespace {
Tensor make_tensor(Shape shape, std::initializer_list<float> values) {
    auto tensor = Tensor::zeros(DType::f32, std::move(shape));
    assert(tensor);
    std::size_t i = 0;
    for (float value : values) {
        auto status = detail::linear(tensor->view(), i++, value);
        assert(status);
    }
    return std::move(*tensor);
}

float at(TensorView tensor, std::size_t i) {
    auto value = detail::linear(tensor, i);
    assert(value);
    return *value;
}
}

int main() {
    auto parameters = make_tensor({2}, {1.0f, -2.0f});
    auto gradient = make_tensor({2}, {0.5f, -1.0f});
    auto momentum = MomentumSGD::create(parameters.view(), 0.1f, 0.5f);
    assert(momentum);
    auto first = momentum->step(parameters.view(), gradient.view());
    assert(first && momentum->step_count() == 1);
    assert(std::abs(at(first->view(), 0) - 0.95f) < 1e-6f);
    assert(std::abs(at(first->view(), 1) + 1.9f) < 1e-6f);
    auto gradient2 = make_tensor({2}, {1.0f, -0.5f});
    auto second = momentum->step(first->view(), gradient2.view());
    assert(second && momentum->step_count() == 2);
    assert(std::abs(at(momentum->velocity(), 0) - 1.25f) < 1e-6f);
    assert(std::abs(at(momentum->velocity(), 1) + 1.0f) < 1e-6f);

    auto bad_gradient = make_tensor({2}, {0.25f, std::numeric_limits<float>::infinity()});
    auto saved_velocity = at(momentum->velocity(), 0);
    auto failed_momentum = momentum->step(second->view(), bad_gradient.view());
    assert(!failed_momentum && momentum->step_count() == 2);
    assert(at(momentum->velocity(), 0) == saved_velocity);

    auto rms = RMSProp::create(parameters.view(), 0.1f, 0.5f, 1e-8f);
    assert(rms);
    auto rms_first = rms->step(parameters.view(), gradient.view());
    assert(rms_first && rms->step_count() == 1);
    assert(std::abs(at(rms->mean_square(), 0) - 0.125f) < 1e-6f);
    assert(std::abs(at(rms->mean_square(), 1) - 0.5f) < 1e-6f);
    auto rms_gradient2 = make_tensor({2}, {1.0f, 0.5f});
    auto rms_second = rms->step(rms_first->view(), rms_gradient2.view());
    assert(rms_second && rms->step_count() == 2);
    assert(std::abs(at(rms->mean_square(), 0) - 0.5625f) < 1e-6f);
    assert(std::abs(at(rms->mean_square(), 1) - 0.375f) < 1e-6f);

    auto saved_square = at(rms->mean_square(), 0);
    auto failed_rms = rms->step(rms_second->view(), bad_gradient.view());
    assert(!failed_rms && rms->step_count() == 2);
    assert(at(rms->mean_square(), 0) == saved_square);

    auto mismatch = make_tensor({1}, {1.0f});
    auto failed_shape = rms->step(mismatch.view(), mismatch.view());
    assert(!failed_shape && rms->step_count() == 2);
    assert(at(rms->mean_square(), 0) == saved_square);
    return 0;
}
