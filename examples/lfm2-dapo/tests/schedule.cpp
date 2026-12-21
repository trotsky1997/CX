// SPDX-License-Identifier: Apache-2.0
#include "training.hpp"
#include "../src/initialization.hpp"
#include <array>

using namespace dapo;

static void initialization_test() {
    require(adapter_unit(0) == 0.f && adapter_unit(1) == 0x1p-64f &&
                adapter_unit(UINT64_MAX) == 0x1.fffffep-1f,
            "uniform interval endpoints");
    auto half = std::uint64_t{1} << 63;
    auto tie = std::uint64_t{1} << 39;
    require(adapter_unit(half) == .5f && adapter_unit(half + tie) == .5f &&
                std::bit_cast<std::uint32_t>(adapter_unit(half + tie + 1)) == 0x3f000001u &&
                std::bit_cast<std::uint32_t>(adapter_unit(half + 3 * tie)) == 0x3f000002u,
            "adapter initialization must round ties to even");
    // A fused multiply-add differs by one ULP for this feed-forward width.
    float radius = 1.f / std::sqrt(4608.f);
    require(std::bit_cast<std::uint32_t>(adapter_weight(0xbadfeed012345678ULL, radius)) ==
                0x3bde07d4u,
            "adapter product rounding");
}

static void restore_test() {
    auto opt = test_settings();
    require(opt.save_at(2, 5) && !opt.save_at(3, 5) && opt.save_at(4, 5) && opt.save_at(5, 5),
            "resume at batch one must retain global cadence and always save the last batch");
    std::vector<Problem> data = {{{1, 2}, "4"}, {{1, 3, 4}, "-17"}};
    TrainingState state(42);
    state.config = settings(data, opt);
    require(parse(state.config, "settings").at("integerReward").integer() == 2,
            "integer scorer version");
    opt.integer_reward = IntegerReward::v1;
    require(settings(data, opt) != state.config, "distinguish legacy reward on restart");
    std::mt19937_64 rng(18);
    rng.discard(523);
    std::ostringstream text;
    text << rng;
    Object saved{{"config", state.config}, {"random", text.str()}};
    state.batches = 3;
    state.updates = 18; // 3 batches * 2 epochs * ceil(8/3) minibatches
    restore_schedule(saved, state);
    require(state.random == rng, "random state round trip");
    auto rejects = [&](std::uint64_t updates, const std::string &random,
                       const std::string &config) {
        TrainingState broken(0);
        broken.batches = 3;
        broken.updates = updates;
        broken.config = config;
        try {
            restore_schedule(Object{{"config", state.config}, {"random", random}}, broken);
        } catch (const std::runtime_error &) {
            return true;
        }
        return false;
    };
    require(rejects(12, text.str(), state.config) && rejects(19, text.str(), state.config),
            "inconsistent Adam count");
    require(rejects(18, text.str() + " 123", state.config) && rejects(18, "42", state.config),
            "corrupt random state");
    require(rejects(18, text.str(), settings(data, opt)), "reward changed across restart");
}

static void sampling_test() {
    std::mt19937_64 source(42), restored(0);
    std::array<float, 3> logp = {std::log(.2f), std::log(.3f), std::log(.5f)};
    double entropy = 0;
    auto before = source;
    require(choose(logp, source, false, entropy) == 2 && before == source,
            "greedy inference consumed the training RNG");
    require(std::abs(entropy - 1.029653014) < 1e-6, "categorical entropy");
    std::array<int, 3> counts{};
    for (int i = 0; i < 10000; ++i) {
        if (i == 3333) {
            std::stringstream saved;
            saved << source;
            saved >> restored;
        }
        int action = choose(logp, source, true, entropy);
        ++counts.at(action);
        if (i >= 3333) {
            double scratch = 0;
            require(action == choose(logp, restored, true, scratch), "sampler restart");
        }
    }
    require(std::abs(counts[0] - 2000) < 200 && std::abs(counts[1] - 3000) < 200 &&
                std::abs(counts[2] - 5000) < 200,
            "categorical sampling drift");
    Batch batch;
    Rollout short_one{{1, 2, 7}, {-.1f, -.5f}, {true, 1}, true};
    Rollout long_one{{1, 2, 5, 8}, {-.1f, -.3f, -.6f}, {false, -1.5}, false};
    batch.observe(0, short_one);
    batch.observe(0, long_one);
    batch.retain(short_one);
    batch.retain(long_one);
    require(batch.multi == 1 && batch.max_non_eos == 3 && batch.tokens == 5 &&
                batch.sampled_tokens == 5 && batch.stopped == 1 && batch.penalized == 1,
            "count non-EOS tokens and truncation separately");
    Batch changed;
    changed.observe(0, short_one);
    long_one.ids.back() = 9;
    changed.observe(0, long_one);
    require(changed.trace.id != batch.trace.id, "trace ignored changed sample");
}

int main() {
    initialization_test();
    restore_test();
    sampling_test();
    std::cout << "DAPO cadence, restart and sampling checks passed\n";
}
