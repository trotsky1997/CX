// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/scheduled_adamw.hpp>
#include <array>
#include <cassert>
#include <cmath>
#include <limits>

int main() {
    using namespace cx::tensor;
    auto p = Tensor::zeros(DType::f32, {1});
    auto g = Tensor::zeros(DType::f32, {1});
    assert(p && g);
    const std::array<std::size_t, 1> i{0};
    assert(write_f32(p->view(), i, 1.0f));
    assert(write_f32(g->view(), i, 1.0f));
    auto opt = AdamW::create(p->view(), 0.5f, 0.0f, 0.0f);
    assert(opt);
    ScheduledAdamW trained(std::move(*opt), OptimizerSchedule::step(0.1f, 1, 0.5f));
    assert(std::abs(trained.next_learning_rate() - 0.1f) < 1e-6f);
    auto first = trained.step(p->view(), g->view());
    assert(first && trained.step_count() == 1);
    assert(std::abs(*read_f32(first->view(), i) - 0.9f) < 1e-5f);
    assert(write_f32(g->view(), i, std::numeric_limits<float>::infinity()));
    assert(!trained.step(first->view(), g->view()));
    assert(trained.step_count() == 1);
    assert(std::abs(trained.next_learning_rate() - 0.05f) < 1e-6f);
    assert(write_f32(g->view(), i, 1.0f));
    auto second = trained.step(first->view(), g->view());
    assert(second && trained.step_count() == 2);
    assert(std::abs(*read_f32(second->view(), i) - 0.85f) < 1e-5f);
    assert(trained.schedule_state().completed_steps == 2);
}
