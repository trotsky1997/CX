// SPDX-License-Identifier: Apache-2.0
#include "batch_gradient.hpp"
#include "../src/network.hpp"
#include "../src/objective.hpp"
#include <bit>
#include <iostream>
#include <random>

int main() {
    using namespace dapo;
    for (auto mode : {Tune::full, Tune::lora})
        for (int residency : {0, 1, 2}) {
            Setup cfg;
            cfg.mode = mode;
            cfg.host_optimizer = residency == 1;
            cfg.offload = residency == 2;
            cfg.fp32 = true;
            std::mt19937 rng(67);
            std::normal_distribution<float> gaussian(0, .12f);
            Network model(Architecture::tiny(), cfg, [&](const ParamShape &p) {
                std::vector<std::uint16_t> data;
                for (std::size_t i = 0; i < p.count(); ++i) {
                    auto x = gaussian(rng) + (p.shape.size() == 1 ? 1.f : 0.f);
                    data.push_back(std::uint16_t(std::bit_cast<unsigned>(x) >> 16));
                }
                return data;
            });
            if (mode == Tune::lora)
                check_initialization(model);
            std::vector<int> ids = {1, 4, 5, 6, 3, 4, 8};
            std::vector<float> seed = {.35f, -.76f, .5f, .41f};
            auto initial = model.inspect();
            auto before = model.score(ids, 3, .9f, true);
            model.backward(seed);
            constexpr float lr = .002f;
            auto stats = model.step(lr, .3f, .01f, 1);
            if (mode == Tune::lora)
                check_adam_steps(model, lr);
            require(stats.grad_norm > 0 && stats.clip_scale > 0 && stats.clip_scale <= 1 &&
                        stats.delta_norm > 0,
                    "AdamW failed");
            auto after = model.score(ids, 3, .9f, false);
            require(before != after, "weights did not change output");
            auto memory = model.inspect();
            require(initial.peak_pool_used > 0 && memory.peak_pool_used >= initial.peak_pool_used &&
                        memory.peak_pool_reserved >= memory.peak_pool_used &&
                        memory.peak_pool_reserved >= initial.peak_pool_reserved,
                    "unexpected CUDA memory pool high-water marks");
            for (std::size_t i = 0; i < after.size(); ++i) {
                auto next = model.next(std::span(ids).first(3 + i), .9f);
                require(std::abs(next[ids[3 + i]] - after[i]) < 1e-4f, "noncausal scoring");
                double sum = 0;
                for (float x : next)
                    sum += std::exp(x);
                require(std::abs(sum - 1) < 1e-5, "softmax mass");
            }
            // Check a short prompt, a long prompt and divergent sibling continuations.
            for (int length : {1, 2, 4}) {
                auto prefix = std::span(ids).first(length);
                auto compare = [&](const auto &v, std::span<const int> sequence) {
                    auto expected = model.next(sequence, .9f);
                    for (std::size_t i = 0; i < expected.size(); i++)
                        require(std::abs(v.at(i) - expected[i]) < 1e-4f, "cached decoder mismatch");
                };
                compare(model.begin(prefix, .9f), prefix);
                for (int branch : {4, 9, 4}) {
                    model.rewind();
                    std::vector<int> whole(prefix.begin(), prefix.end());
                    for (int id : {branch, 11, 5, branch}) {
                        whole.push_back(id);
                        compare(model.append(id, .9f), whole);
                    }
                }
            }
            model.finish();
            auto errors = model.check_gradients();
            int failed = 0;
            for (auto &e : errors) {
                std::cout << e.name << " " << e.actual << " " << e.numerical << " " << e.relative
                          << "\n";
                if (!std::isfinite(e.relative) ||
                    (e.relative > .035 && std::abs(e.actual - e.numerical) > .0006))
                    ++failed;
            }
            std::cout << errors.size() << " derivative checks, " << failed << " failures"
                      << std::endl;
            require(!failed && errors.size() == model.fields(false).size(),
                    "finite difference failure");
            check_batch_gradient(model);
        }
}
