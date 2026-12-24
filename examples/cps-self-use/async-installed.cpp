// SPDX-License-Identifier: Apache-2.0
#include <cx/async.hpp>

#include <array>
#include <atomic>
#include <cstdio>
#include <exception>
#include <memory>
#include <stop_token>
#include <utility>

int main() {
    using cx::async::Executor;
    using cx::async::WorkScope;

    auto executor_result = Executor::create(2, 2);
    if (!executor_result) {
        std::fprintf(stderr, "Executor creation failed (%d)\n",
                     static_cast<int>(executor_result.error()));
        return 1;
    }
    auto executor = std::move(*executor_result);

    // The scope borrows the executor. Keep both the executor and the job
    // results alive until the scope has joined every accepted job.
    std::array<std::atomic<int>, 2> values{};
    auto scope_result = WorkScope::create(*executor, values.size());
    if (!scope_result) {
        std::fprintf(stderr, "WorkScope creation failed (%d)\n",
                     static_cast<int>(scope_result.error()));
        return 2;
    }
    auto scope = std::move(*scope_result);

    auto first = scope->submit([&values](std::stop_token) {
        values[0].store(20, std::memory_order_relaxed);
    });
    if (!first) {
        std::fprintf(stderr, "First submission failed (%d)\n",
                     static_cast<int>(first.error()));
        return 3;
    }

    auto second = scope->submit([&values](std::stop_token) {
        values[1].store(22, std::memory_order_relaxed);
    });
    if (!second) {
        std::fprintf(stderr, "Second submission failed (%d)\n",
                     static_cast<int>(second.error()));
        return 4;
    }

    auto outcomes = scope->drain();
    if (!outcomes) {
        std::fprintf(stderr, "WorkScope drain failed (%d)\n",
                     static_cast<int>(outcomes.error()));
        return 5;
    }

    if (outcomes->size() != 2 || (*outcomes)[0].index != *first ||
        (*outcomes)[1].index != *second) {
        std::fputs("Unexpected WorkScope outcomes\n", stderr);
        return 6;
    }
    for (const auto& outcome : *outcomes) {
        if (!outcome.succeeded()) {
            try {
                std::rethrow_exception(outcome.failure);
            } catch (const std::exception& error) {
                std::fprintf(stderr, "Job %zu failed: %s\n", outcome.index, error.what());
            } catch (...) {
                std::fprintf(stderr, "Job %zu failed with an unknown exception\n", outcome.index);
            }
            return 7;
        }
    }

    const int sum = values[0].load(std::memory_order_relaxed) +
                    values[1].load(std::memory_order_relaxed);
    scope.reset();
    auto shutdown = executor->shutdown();
    if (!shutdown) {
        std::fprintf(stderr, "Executor shutdown failed (%d)\n",
                     static_cast<int>(shutdown.error()));
        return 8;
    }

    if (sum != 42) {
        std::fprintf(stderr, "Unexpected sum %d\n", sum);
        return 9;
    }
    std::printf("%d\n", sum);
    return 0;
}
