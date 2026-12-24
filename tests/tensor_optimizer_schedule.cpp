// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/tensor/optimizer_schedule.hpp"
#include "../support/cx/tensor/optimizers.hpp"
#include "../support/cx/tensor/optimizer.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <stdexcept>

namespace {
using namespace cx::tensor;

void check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "Schedule test failed: %s\n", message);
        std::abort();
    }
}

void near(float actual, float expected) {
    check(std::fabs(actual - expected) <= 1e-6f, "unexpected rate");
}

template<class Function>
void invalid(Function function) {
    try {
        function();
    } catch (const std::invalid_argument&) {
        return;
    }
    check(false, "expected invalid_argument");
}

void test_constant() {
    auto schedule = OptimizerSchedule::constant(0.25f);
    near(schedule.rate_at(0), 0.25f);
    near(schedule.rate_at(std::numeric_limits<std::size_t>::max()), 0.25f);
    near(OptimizerSchedule::constant(0.0f).rate_at(3), 0.0f);
}

void test_cosine() {
    auto schedule = OptimizerSchedule::warmup_cosine(1.0f, 0.2f, 2, 6);
    near(schedule.rate_at(0), 0.0f);
    near(schedule.rate_at(1), 0.5f);
    near(schedule.rate_at(2), 1.0f);
    near(schedule.rate_at(3), 0.2f + 0.4f * (1.0f + std::sqrt(0.5f)));
    near(schedule.rate_at(4), 0.6f);
    near(schedule.rate_at(6), 0.2f);
    near(schedule.rate_at(std::numeric_limits<std::size_t>::max()), 0.2f);
    auto no_warmup = OptimizerSchedule::warmup_cosine(1.0f, 0.0f, 0, 2);
    near(no_warmup.rate_at(0), 1.0f);
    near(no_warmup.rate_at(1), 0.5f);
    near(no_warmup.rate_at(2), 0.0f);
}

void test_step() {
    auto schedule = OptimizerSchedule::step(1.0f, 3, 0.5f);
    near(schedule.rate_at(0), 1.0f);
    near(schedule.rate_at(2), 1.0f);
    near(schedule.rate_at(3), 0.5f);
    near(schedule.rate_at(5), 0.5f);
    near(schedule.rate_at(6), 0.25f);
    near(schedule.rate_at(std::numeric_limits<std::size_t>::max()), 0.0f);
    near(OptimizerSchedule::step(0.5f, 1, 1.0f).rate_at(100), 0.5f);
}

void test_errors() {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    invalid([] { OptimizerSchedule::constant(-1.0f); });
    invalid([&] { OptimizerSchedule::constant(nan); });
    invalid([&] { OptimizerSchedule::constant(inf); });
    invalid([] { OptimizerSchedule::warmup_cosine(1, 2, 0, 4); });
    invalid([] { OptimizerSchedule::warmup_cosine(1, 0, 4, 4); });
    invalid([] { OptimizerSchedule::warmup_cosine(1, 0, 0, 0); });
    invalid([] { OptimizerSchedule::step(1, 0, 0.5f); });
    invalid([] { OptimizerSchedule::step(1, 1, 0); });
    invalid([] { OptimizerSchedule::step(1, 1, 2); });
    invalid([&] { OptimizerSchedule::step(1, 1, nan); });
    ScheduleState state;
    state.config.kind = static_cast<ScheduleKind>(-1);
    invalid([&] { OptimizerSchedule::from_state(state); });
}

template<class Optimizer>
void check_counter_and_checkpoint(const Optimizer& optimizer) {
    auto schedule = OptimizerSchedule::warmup_cosine(0.5f, 0.1f, 2, 10);
    const auto checkpoint = schedule.state_for(optimizer);
    check(checkpoint.completed_steps == optimizer.step_count(), "checkpoint counter");
    auto restored = OptimizerSchedule::from_state(checkpoint);
    near(restored.rate_at(checkpoint.completed_steps), schedule.rate_for(optimizer));
}

void test_real_optimizers() {
    auto tensor_result = Tensor::allocate(DType::f32, {1});
    // Result values are exercised through the same public factories as training.
    if (!tensor_result) {
        check(false, "tensor allocation");
        return;
    }
    auto parameters = std::move(tensor_result).value();
    auto view = static_cast<const Tensor&>(parameters).view();
    auto momentum = MomentumSGD::create(view, 0.1f);
    auto rms = RMSProp::create(view, 0.1f);
    auto adam = AdamW::create(view, 0.1f);
    check(static_cast<bool>(momentum), "momentum creation");
    check(static_cast<bool>(rms), "RMSProp creation");
    check(static_cast<bool>(adam), "AdamW creation");
    check_counter_and_checkpoint(momentum.value());
    check_counter_and_checkpoint(rms.value());
    check_counter_and_checkpoint(adam.value());
}

} // namespace

int main() {
    test_constant();
    test_cosine();
    test_step();
    test_errors();
    test_real_optimizers();
}
