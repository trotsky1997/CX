// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/runner.hpp>

#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <stop_token>
#include <utility>
#include <vector>

namespace cx::api {

// Owns an ordered set of shutdown actions and the stop source used to ask a
// server to begin draining. Actions run once, in registration order, after the
// server has drained. Shared resources can be captured by the actions or held
// by the caller for the same application lifetime.
class ShutdownHooks {
public:
    using Hook = std::function<void(const ServerReport&)>;

    ShutdownHooks() = default;
    ShutdownHooks(const ShutdownHooks&) = delete;
    ShutdownHooks& operator=(const ShutdownHooks&) = delete;

    // Returns false for an empty hook or after shutdown execution has begun.
    bool add(Hook hook);

    // Requests cooperative server stop. This never terminates a process or
    // interrupts a handler that does not return cooperatively.
    void request_stop() noexcept;
    std::stop_token stop_token() const noexcept { return stop_source_.get_token(); }

    // Runs every registered hook once in registration order. Exceptions are
    // collected rather than preventing later hooks from running. Repeated
    // calls return an empty result and never invoke hooks twice.
    std::vector<std::exception_ptr> close(const ServerReport& report) noexcept;

    // Combines the caller's existing RunnerCallbacks with this hook set.
    // Startup is forwarded unchanged; shutdown forwards first, then invokes
    // the registered hooks. Exceptions from either source are collected.
    RunnerCallbacks callbacks(RunnerCallbacks existing = {});

private:
    std::stop_source stop_source_;
    std::mutex mutex_;
    std::vector<Hook> hooks_;
    bool closed_ = false;
};

} // namespace cx::api
