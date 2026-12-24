// SPDX-License-Identifier: Apache-2.0
#include "cx/tensor/scheduled_momentum_rmsprop.hpp"

#include <cmath>
#include <cstdlib>
#include <limits>
#include <utility>

using namespace cx::tensor;

namespace {

void require(bool condition) {
    if (!condition) std::abort();
}

template<class T>
T take(Result<T> result) {
    require(result.has_value());
    return std::move(*result);
}

Tensor make_tensor(float a, float b) {
    auto tensor = take(Tensor::allocate(DType::f32, {2}));
    const auto first = index_from_linear(tensor.shape(), 0);
    const auto second = index_from_linear(tensor.shape(), 1);
    require(write_f32(tensor.view(), first, a).has_value());
    require(write_f32(tensor.view(), second, b).has_value());
    return tensor;
}

float at(TensorView view, std::size_t i) {
    return take(read_f32(view, index_from_linear(view.layout.shape, i)));
}

void near(float actual, float expected) {
    require(std::abs(actual - expected) < 1e-5f);
}

void momentum_tests() {
    auto p = make_tensor(2.0f, -2.0f);
    auto g = make_tensor(1.0f, -1.0f);
    auto bad = make_tensor(1.0f, std::numeric_limits<float>::quiet_NaN());
    auto opt = take(MomentumSGD::create(p.view(), 0.1f, 0.5f, 0.0f));
    auto invalid = opt.step(p.view(), g.view(), -1.0f);
    require(!invalid && opt.step_count() == 0);
    auto failed = opt.step(p.view(), bad.view(), 0.4f);
    require(!failed && opt.step_count() == 0);
    near(at(opt.velocity(), 0), 0.0f);
    auto first = take(opt.step(p.view(), g.view(), 0.5f));
    near(at(first.view(), 0), 1.5f);
    near(at(first.view(), 1), -1.5f);
    auto second = take(opt.step(first.view(), g.view()));
    near(at(second.view(), 0), 1.35f);
    require(opt.step_count() == 2);

    ScheduledMomentumSGD scheduled(std::move(opt), OptimizerSchedule::step(0.4f, 2, 0.5f));
    near(scheduled.next_learning_rate(), 0.2f);
    failed = scheduled.step(second.view(), bad.view());
    require(!failed && scheduled.step_count() == 2);
    near(at(scheduled.optimizer().velocity(), 0), 1.5f);
    near(scheduled.next_learning_rate(), 0.2f);
    auto third = take(scheduled.step(second.view(), g.view()));
    near(at(third.view(), 0), 1.0f);
    require(scheduled.schedule_state().completed_steps == 3);
    auto restored_schedule = OptimizerSchedule::from_state(scheduled.schedule_state());
    near(restored_schedule.rate_for(scheduled.optimizer()), scheduled.next_learning_rate());
}

void rmsprop_tests() {
    auto p = make_tensor(2.0f, -2.0f);
    auto g = make_tensor(1.0f, -1.0f);
    auto bad = make_tensor(1.0f, std::numeric_limits<float>::infinity());
    auto opt = take(RMSProp::create(p.view(), 0.1f, 0.0f, 1e-8f, 0.0f));
    auto invalid = opt.step(p.view(), g.view(), std::numeric_limits<float>::quiet_NaN());
    require(!invalid && opt.step_count() == 0);
    auto first = take(opt.step(p.view(), g.view(), 0.5f));
    near(at(first.view(), 0), 1.5f);
    near(at(opt.mean_square(), 0), 1.0f);
    auto second = take(opt.step(first.view(), g.view()));
    near(at(second.view(), 0), 1.4f);
    ScheduledRMSProp scheduled(std::move(opt), OptimizerSchedule::constant(0.25f));
    auto failed = scheduled.step(second.view(), bad.view());
    require(!failed && scheduled.step_count() == 2);
    near(at(scheduled.optimizer().mean_square(), 0), 1.0f);
    auto third = take(scheduled.step(second.view(), g.view()));
    near(at(third.view(), 0), 1.15f);
    near(at(third.view(), 1), -1.15f);
    require(scheduled.schedule_state().completed_steps == 3);
    near(scheduled.next_learning_rate(), 0.25f);
}

void overflow_tests() {
    auto p = make_tensor(1.0f, 1.0f);
    auto g = make_tensor(1.0f, 1.0f);
    auto velocity = make_tensor(0.0f, 0.0f);
    auto opt = take(MomentumSGD::from_state(std::move(velocity),
        std::numeric_limits<std::size_t>::max(), 0.1f));
    auto failed = opt.step(p.view(), g.view(), 0.2f);
    require(!failed && opt.step_count() == std::numeric_limits<std::size_t>::max());
    near(at(opt.velocity(), 0), 0.0f);
    auto square = make_tensor(0.0f, 0.0f);
    auto rms = take(RMSProp::from_state(std::move(square),
        std::numeric_limits<std::size_t>::max(), 0.1f));
    auto rms_failed = rms.step(p.view(), g.view(), 0.2f);
    require(!rms_failed && rms.step_count() == std::numeric_limits<std::size_t>::max());
    near(at(rms.mean_square(), 0), 0.0f);
}

} // namespace

int main() {
    momentum_tests();
    rmsprop_tests();
    overflow_tests();
}
