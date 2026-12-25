// SPDX-License-Identifier: Apache-2.0
#include "parallel.hpp"
#include "detail/seed_order.hpp"
#include <algorithm>
#include <chrono>
#include <exception>
#include <limits>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

namespace cx::test {
namespace {
std::string describe_error(std::exception_ptr error) {
    try {
        std::rethrow_exception(error);
    } catch (const std::exception& e) {
        return e.what();
    } catch (...) {
        return "non-standard exception";
    }
}
}

RunResult ParallelRunner::run(const Registry& registry, const RunOptions& options) const {
    const auto started = std::chrono::steady_clock::now();
    RunResult result;
    auto finish = [&] {
        if (result.cancelled && result.error.empty()) result.error = "test run cancelled";
        result.elapsed_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - started).count();
        return std::move(result);
    };
    result.repeat = options.repeat;
    result.seed = options.seed;
    result.registration_issues = registry.issues();
    if (!result.registration_issues.empty()) return finish();
    if (options.stop.stop_requested()) { result.cancelled = true; return finish(); }
    if (!options.repeat) { result.error = "repeat must be at least one"; return finish(); }
    if(options.capture_output) {
        result.error = "global stream capture requires the serial runner";
        return finish();
    }
    if (options.listener) {
        result.error = "live event listeners require the serial runner; use notify_results after parallel completion";
        return finish();
    }
    if (workers_ == 0) {
        result.error = "parallel runner requires at least one worker";
        return finish();
    }

    struct Job {
        Registry registry;
        std::size_t repetition;
    };
    std::vector<Job> jobs;
    std::vector<std::optional<TestResult>> completed;
    try {
        // Keep selection pointers in a local snapshot. A caller-thread filter
        // may register a test without invalidating this run's definitions.
        const auto definitions = registry.tests();
        std::vector<const TestCase*> ordered;
        for (const auto& test : definitions) ordered.push_back(&test);
        std::sort(ordered.begin(), ordered.end(), [](const auto* a, const auto* b) {
            return a->info.id < b->info.id;
        });
        std::vector<const TestCase*> selected;
        for (const auto* test : ordered) {
            if (options.stop.stop_requested()) { result.cancelled = true; return finish(); }
            if (!options.filter || options.filter(test->info)) selected.push_back(test);
            result.selected = selected.size();
            if (options.stop.stop_requested()) { result.cancelled = true; return finish(); }
        }
        result.selected = selected.size();
        if (options.stop.stop_requested()) { result.cancelled = true; return finish(); }
        if (options.repeat && selected.size() > std::numeric_limits<std::size_t>::max() / options.repeat) {
            result.error = "parallel runner job count overflow";
            return finish();
        }
        if (selected.size() * options.repeat > options.max_invocations) {
            result.error = "selected test invocations exceed the configured limit";
            return finish();
        }
        detail::seed_order(selected, options.seed);
        jobs.reserve(selected.size() * options.repeat);
        for (const auto* test : selected) {
            for (std::size_t repetition = 0; repetition < options.repeat; ++repetition) {
                jobs.push_back(Job{{}, repetition});
                if (!jobs.back().registry.add(*test)) {
                    result.error = "parallel runner could not prepare a test";
                    return finish();
                }
            }
        }
        completed.resize(jobs.size());
        result.tests.reserve(jobs.size());
    } catch (...) {
        result.error = "parallel runner preparation failed: " + describe_error(std::current_exception());
        return finish();
    }
    if (jobs.empty()) return finish();

    std::mutex mutex;
    std::size_t next = 0;
    bool stopped = false;
    std::exception_ptr worker_error;
    auto work = [&] {
        for (;;) {
            std::size_t index;
            {
                std::lock_guard lock(mutex);
                if (stopped || options.stop.stop_requested() || next == jobs.size()) return;
                index = next++;
            }
            try {
                RunOptions single_options;
                single_options.stop = options.stop;
                auto single = Runner{}.run(jobs[index].registry, single_options);
                if (single.cancelled && single.tests.empty()) return;
                if (!single.cancelled && !single.error.empty()) throw std::runtime_error(single.error);
                if (!single.registration_issues.empty() || single.tests.size() != 1)
                    throw std::runtime_error("unexpected single-test runner result");
                single.tests.front().repetition = jobs[index].repetition;
                const bool failed = single.tests.front().status == Status::failed;
                completed[index].emplace(std::move(single.tests.front()));
                if (single.cancelled || (options.fail_fast && failed)) {
                    std::lock_guard lock(mutex);
                    stopped = true;
                }
            } catch (...) {
                std::lock_guard lock(mutex);
                if (!worker_error) worker_error = std::current_exception();
                stopped = true;
                return;
            }
        }
    };

    std::vector<std::jthread> workers;
    std::exception_ptr startup_error;
    try {
        const auto count = std::min(workers_, jobs.size());
        workers.reserve(count);
        for (std::size_t i = 0; i < count; ++i) workers.emplace_back(work);
    } catch (...) {
        startup_error = std::current_exception();
        std::lock_guard lock(mutex);
        stopped = true;
    }
    // Destruction joins every started worker before accessing its results.
    workers.clear();
    result.cancelled = options.stop.stop_requested();
    if (startup_error)
        result.error = "parallel runner worker startup failed: " + describe_error(startup_error);
    if (worker_error) {
        if (!result.error.empty()) result.error += "\n";
        result.error += "parallel runner worker failed: " + describe_error(worker_error);
    }
    for (auto& entry : completed) {
        if (!entry) continue;
        switch (entry->status) {
        case Status::passed: ++result.passed; break;
        case Status::failed: ++result.failed; break;
        case Status::skipped: ++result.skipped; break;
        }
        result.tests.push_back(std::move(*entry));
    }
    return finish();
}

} // namespace cx::test
