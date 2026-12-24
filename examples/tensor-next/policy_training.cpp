// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor.hpp>
#include "../lfm2-dapo/src/rollout_tensor_batch.hpp"
#include "../lfm2-dapo/src/tensor_training.hpp"
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

// A small trainable categorical policy demonstrates the native data/loss,
// logits gradient, grouped AdamW and checkpoint chain. It does not load LFM2.
int main() {
    using namespace cx::tensor;
    try {
        std::vector<dapo::Problem> problems{{{0}, ""}};
        std::vector<dapo::Rollout> rollouts;
        std::vector<std::size_t> group_sizes{2};
        for (int label : {1, 2}) {
            dapo::Rollout row;
            row.ids = {0, label};
            row.old = {-std::log(3.f)};
            row.outcome.advantage = label == 1 ? 1.0 : -1.0;
            rollouts.push_back(std::move(row));
        }
        auto batch = dapo::make_rollout_tensor_batch(problems,
            rollouts, group_sizes, {.vocab_size = 3});
        dapo::TensorRolloutBatch policy_batch(problems, rollouts, group_sizes, 3, default_max_bytes);
        auto initial = Tensor::allocate(DType::f32, {2, 1, 3}).value();
        std::vector<checkpoint::NamedTensor> parameters;
        parameters.emplace_back("policy.logits", std::move(initial));
        std::vector<AdamWGroupConfig> groups{{"policy", {"policy.logits"}, 0.05f, 0.01f}};
        ParameterGroupAdamW optimizer(groups, std::move(parameters));
        auto selected = sequence_token_log_probabilities(optimizer.parameter("policy.logits"),
            batch.training.labels, batch.response_mask).value();
        std::array<float, 2> weights;
        double loss = 0;
        for (std::size_t row = 0; row < 2; ++row) {
            const std::array<float, 1> current{read_f32(selected.values.view(), Shape{row, 0}).value()};
            auto term = policy_batch.objective(row, current, 0.2, 0.28, 2);
            weights[row] = term.gradient.at(0);
            loss += term.loss;
        }
        auto gradient = sequence_token_log_probabilities(optimizer.parameter("policy.logits"),
            batch.training.labels, batch.response_mask, weights).value();
        optimizer.step({{"policy.logits", gradient.gradient.view()}});
        auto state = optimizer.checkpoint();
        auto views = [](const auto& tensors) {
            std::vector<NamedTensorView> result;
            for (const auto& item : tensors) result.push_back({item.name, item.tensor.view()});
            return result;
        };
        auto parameters_view = views(state.parameters), first = views(state.first_moments), second = views(state.second_moments);
        auto image = training_checkpoint::save({state.step, parameters_view, {}, first, second}).value();
        auto loaded = training_checkpoint::load(image.bytes()).value();
        auto resumed = ParameterGroupAdamW::restore(groups, std::move(loaded));
        auto updated = sequence_token_log_probabilities(resumed.parameter("policy.logits"),
            batch.training.labels, batch.response_mask).value();
        std::cout << "native categorical policy loss=" << loss << " step=" << resumed.step_count()
                  << " positiveLogp=" << read_f32(updated.values.view(), Shape{0, 0}).value()
                  << " checkpointBytes=" << image.size() << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
