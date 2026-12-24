// SPDX-License-Identifier: Apache-2.0
#include "../examples/lfm2-dapo/src/rollout_tensor_batch.hpp"
#include "../examples/lfm2-dapo/src/tensor_training.hpp"
#include "tensor_training_fixture.hpp"
#include "../examples/lfm2-dapo/src/options.hpp"
#include <array>
#include <limits>

using tensor_test::require;
using tensor_test::close;
template<class F> void rejected(F&& action) {
    bool failed = false;
    try { action(); } catch (const std::exception&) { failed = true; }
    require(failed, "expected Tensor consumer input error");
}
int main() {
    std::vector<dapo::Problem> problems{{{1, 2}, ""}};
    std::vector<dapo::Rollout> rollouts;
    std::vector<std::size_t> group_sizes{2};
    dapo::Rollout first, second;
    first.ids = {1, 2, 3, 4}; first.old = {-1.f, -1.f}; first.outcome.advantage = 1;
    second.ids = {1, 2, 5}; second.old = {-1.f}; second.outcome.advantage = -1;
    rollouts.push_back(std::move(first)); rollouts.push_back(std::move(second));
    dapo::TensorRolloutBatch tensor(problems, rollouts, group_sizes, 8, cx::tensor::default_max_bytes);
    require(tensor.rows() == 2 && tensor.time() == 3, "prompt-inclusive causal batch extent");
    // The consumer owns its old scores/advantages after construction.
    rollouts[0].old.assign({-100.f,-100.f});
    rollouts[0].outcome.advantage = 100;
    const std::array<float, 2> current{-1.f, -1.f};
    auto positive = tensor.objective(0, current, .2, .28, 4);
    require(positive.active_tokens == 2 && positive.clipped_tokens == 0, "response-only active positions");
    close(float(positive.loss), -.5f); close(float(positive.kl_sum), 0);
    close(positive.gradient.at(0), -.25f); close(positive.gradient.at(1), -.25f);
    const std::array<float, 1> negative_current{-1.f};
    auto negative = tensor.objective(1, negative_current, .2, .28, 4);
    close(float(negative.loss), .25f); close(negative.gradient.at(0), .25f);
    const std::array<float, 2> outside{-1.f + std::log(2.f), -1.f + std::log(2.f)};
    auto clipped = tensor.objective(0, outside, .2, .28, 4);
    require(clipped.clipped_tokens == 2, "positive advantage upper clip");
    close(clipped.gradient.at(0), 0); close(clipped.gradient.at(1), 0);
    close(float(clipped.loss), -.64f);
    rejected([&]{ tensor.objective(0, negative_current, .2, .28, 4); });
    rejected([&]{ tensor.objective(2, negative_current, .2, .28, 4); });
    rejected([&]{ tensor.objective(0, current, .2, .28, 0); });
    auto nonfinite = current; nonfinite[0] = std::numeric_limits<float>::quiet_NaN();
    rejected([&]{ tensor.objective(0, nonfinite, .2, .28, 4); });
    rejected([&]{ dapo::TensorRolloutBatch tiny(problems, rollouts, group_sizes, 8, 1); });
    std::vector<std::string> arguments{"lfm2-dapo", "train", "--model", "unused-model",
        "--data", "unused.jsonl", "--out", "unused-output", "--tensor-training",
        "--tensor-checkpoints", "--tensor-bytes", "1048576"};
    std::vector<char*> pointers;
    for (auto& argument : arguments) pointers.push_back(argument.data());
    dapo::Options options(static_cast<int>(pointers.size()), pointers.data());
    require(options.tensor_training && options.tensor_checkpoints && options.tensor_bytes == 1048576,
            "normal training flags select native Tensor consumption");
}
