// SPDX-License-Identifier: Apache-2.0
#if defined(CX_LFM2_NATIVE_TENSOR)
#include "rollout_tensor_batch.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

namespace dapo {
namespace {
void check_batch(bool condition, const char *message) {
    if (!condition)
        throw std::invalid_argument(message);
}
} // namespace

RolloutTensorBatch make_rollout_tensor_batch(
    std::span<const Problem> problems, std::span<const Rollout> rollouts,
    std::span<const std::size_t> group_sizes, cx::tensor::TrainingBatchOptions options) {
    check_batch(problems.size() == group_sizes.size(), "one problem required per group");
    std::vector<std::size_t> offsets{0};
    std::size_t total = 0;
    for (auto count : group_sizes) {
        check_batch(count != 0 && count <= rollouts.size() - total, "invalid group size");
        total += count;
        offsets.push_back(total);
    }
    check_batch(total == rollouts.size(), "group sizes do not cover rollouts");

    // Convert the native token type into stable I64 storage for the tensor
    // factory. Spans borrow this storage only during the factory call.
    std::vector<std::vector<std::int64_t>> tokens;
    tokens.reserve(total);
    std::size_t time = 0;
    for (std::size_t g = 0; g < problems.size(); ++g) {
        const auto &prompt = problems[g].ids;
        check_batch(!prompt.empty(), "causal scoring requires a nonempty prompt");
        for (std::size_t row = offsets[g]; row < offsets[g + 1]; ++row) {
            const auto &r = rollouts[row];
            check_batch(r.ids.size() >= prompt.size() &&
                            r.ids.size() - prompt.size() == r.old.size(),
                        "rollout response length does not match prompt");
            check_batch(std::equal(prompt.begin(), prompt.end(), r.ids.begin()),
                        "rollout prompt differs from problem");
            check_batch(std::isfinite(r.outcome.advantage), "nonfinite advantage");
            for (float value : r.old)
                check_batch(std::isfinite(value), "nonfinite old log probability");
            auto &sequence = tokens.emplace_back();
            sequence.reserve(r.ids.size());
            for (auto id : r.ids) {
                check_batch(id >= 0 && static_cast<std::size_t>(id) < options.vocab_size,
                            "token outside vocabulary");
                sequence.push_back(static_cast<std::int64_t>(id));
            }
            time = std::max(time, r.ids.size() - 1);
        }
    }
    if (time && total > std::numeric_limits<std::size_t>::max() / time)
        throw std::length_error("rollout batch size overflow");
    const auto positions = total * time;
    std::vector<std::span<const std::int64_t>> sequences;
    sequences.reserve(total);
    for (const auto &row : tokens)
        sequences.emplace_back(row);
    auto training = cx::tensor::make_training_batch(sequences, options);
    // The factory chooses time from the longest causal sequence.
    if (training.batch_size != total || training.time != time)
        throw std::logic_error("unexpected training batch shape");
    std::vector<std::uint8_t> mask(positions, 0);
    std::vector<float> old(positions, 0);
    std::vector<double> advantages;
    advantages.reserve(total);
    for (std::size_t row = 0; row < total; ++row) {
        const auto &r = rollouts[row];
        advantages.push_back(r.outcome.advantage);
        const auto first = r.ids.size() - r.old.size() - 1;
        for (std::size_t j = 0; j < r.old.size(); ++j) {
            const auto pos = row * time + first + j;
            mask[pos] = 1;
            old[pos] = r.old[j];
        }
    }
    return {std::move(training), std::move(mask), std::move(old),
            std::move(advantages), std::move(offsets)};
}
} // namespace dapo
#endif // CX_LFM2_NATIVE_TENSOR
