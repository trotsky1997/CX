// SPDX-License-Identifier: Apache-2.0
// Source-only unit test. Compile with the project test harness when available.
#include <cx/api/shutdown_hooks.hpp>

#include <cassert>
#include <stdexcept>
#include <vector>

int main() {
    using namespace cx::api;

    ShutdownHooks hooks;
    std::vector<int> order;
    ServerReport report;
    report.accepted = 3;
    report.stopped = true;

    assert(hooks.add([&](const ServerReport& seen) {
        assert(seen.accepted == 3 && seen.stopped);
        order.push_back(1);
    }));
    assert(hooks.add([&](const ServerReport&) {
        order.push_back(2);
        throw std::runtime_error("cleanup failure");
    }));
    assert(hooks.add([&](const ServerReport&) { order.push_back(3); }));

    auto failures = hooks.close(report);
    assert(failures.size() == 1);
    assert((order == std::vector<int>{1, 2, 3}));
    assert(hooks.close(report).empty());
    assert((order == std::vector<int>{1, 2, 3}));
    assert(!hooks.add([](const ServerReport&) {}));

    ShutdownHooks stopping;
    auto token = stopping.stop_token();
    assert(!token.stop_requested());
    stopping.request_stop();
    assert(token.stop_requested());

    ShutdownHooks adapted;
    int prior_calls = 0;
    int hook_calls = 0;
    RunnerCallbacks callbacks;
    callbacks.shutdown = [&](const ServerReport&) { ++prior_calls; };
    assert(adapted.add([&](const ServerReport&) { ++hook_calls; }));
    auto combined = adapted.callbacks(std::move(callbacks));
    assert(combined.shutdown);
    combined.shutdown(report);
    assert(prior_calls == 1 && hook_calls == 1);
    combined.shutdown(report);
    assert(prior_calls == 2 && hook_calls == 1);
}
