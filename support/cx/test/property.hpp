// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "unit.hpp"
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <type_traits>
#include <utility>

namespace cx::test {
class PropertyRandom {
    std::uint64_t state_;
public:
    explicit PropertyRandom(std::uint64_t seed) : state_(seed ? seed : 1) {}
    std::uint64_t next() noexcept {
        state_ ^= state_ >> 12;
        state_ ^= state_ << 25;
        state_ ^= state_ >> 27;
        return state_ * UINT64_C(2685821657736338717);
    }
    std::uint64_t below(std::uint64_t upper) noexcept {
        if (upper == 0) return 0;
        const std::uint64_t threshold = (std::uint64_t(0) - upper) % upper;
        for (;;) {
            const auto value = next();
            if (value >= threshold) return value % upper;
        }
    }
};
struct PropertyOptions {
    std::uint64_t seed = 1;
    std::size_t trials = 100;
    std::size_t max_shrinks = 64;
};
struct NoPropertyShrink {
    template<class T> auto operator()(const T&) const { return std::array<T, 0>{}; }
};
struct NoPropertyDescription {
    template<class T> std::string operator()(const T&) const { return {}; }
};

// Generator receives (PropertyRandom&, zero-based trial). Shrink returns a
// sequence of progressively simpler candidates. Predicate returns true for
// valid examples. Failure records enough information to replay the trial.
template<class Generator, class Predicate, class Shrink = NoPropertyShrink,
         class Describe = NoPropertyDescription>
bool check_property(Context& context, Generator generator, Predicate predicate,
                    PropertyOptions options = {}, Shrink shrink = {}, Describe describe = {},
                    SourceLocation source = SourceLocation::current()) {
    if (options.trials == 0)
        return context.check(false, "property trials", source, "property requires at least one trial");
    PropertyRandom random(options.seed);
    for (std::size_t trial = 0; trial < options.trials; ++trial) {
        auto cancelled = [&] {
            return context.check(false, "property cancelled", source,
                "seed=" + std::to_string(options.seed) + " trial=" + std::to_string(trial));
        };
        if (context.stop_requested()) return cancelled();
        auto sample = std::invoke(generator, random, trial);
        if (context.stop_requested()) return cancelled();
        if (std::invoke(predicate, sample)) {
            if (context.stop_requested()) return cancelled();
            continue;
        }
        using Sample = std::decay_t<decltype(sample)>;
        std::size_t attempts = 0;
        while (attempts < options.max_shrinks && !context.stop_requested()) {
            bool smaller = false;
            for (auto&& candidate : std::invoke(shrink, std::as_const(sample))) {
                if (attempts == options.max_shrinks || context.stop_requested()) break;
                ++attempts;
                if (!std::invoke(predicate, candidate)) {
                    sample = Sample(candidate);
                    smaller = true;
                    break;
                }
            }
            if (!smaller) break;
        }
        std::string failure = "seed=" + std::to_string(options.seed) +
            " trial=" + std::to_string(trial) + " shrink_attempts=" + std::to_string(attempts);
        auto detail = std::invoke(describe, sample);
        if (!detail.empty()) failure += " counterexample=" + detail;
        return context.check(false, "property", source, failure);
    }
    return context.check(true, "property", source);
}
} // namespace cx::test
