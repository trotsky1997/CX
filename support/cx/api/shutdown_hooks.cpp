// SPDX-License-Identifier: Apache-2.0
#include <cx/api/shutdown_hooks.hpp>

#include <utility>

namespace cx::api {

bool ShutdownHooks::add(Hook hook) {
    if (!hook) return false;
    std::lock_guard lock(mutex_);
    if (closed_) return false;
    hooks_.push_back(std::move(hook));
    return true;
}

void ShutdownHooks::request_stop() noexcept {
    stop_source_.request_stop();
}

std::vector<std::exception_ptr> ShutdownHooks::close(const ServerReport& report) noexcept {
    std::vector<Hook> hooks;
    {
        std::lock_guard lock(mutex_);
        if (closed_) return {};
        closed_ = true;
        hooks.swap(hooks_);
    }

    std::vector<std::exception_ptr> failures;
    for (auto& hook : hooks) {
        try {
            hook(report);
        } catch (...) {
            try { failures.push_back(std::current_exception()); }
            catch (...) { /* Preserve noexcept cleanup if allocation fails. */ }
        }
    }
    return failures;
}

RunnerCallbacks ShutdownHooks::callbacks(RunnerCallbacks existing) {
    RunnerCallbacks result;
    result.startup = std::move(existing.startup);
    result.shutdown = [this, prior = std::move(existing.shutdown)](const ServerReport& report) {
        std::vector<std::exception_ptr> failures;
        if (prior) {
            try { prior(report); }
            catch (...) { failures.push_back(std::current_exception()); }
        }
        auto own_failures = close(report);
        failures.insert(failures.end(), own_failures.begin(), own_failures.end());
        if (!failures.empty()) {
            std::rethrow_exception(failures.front());
        }
    };
    return result;
}

} // namespace cx::api
