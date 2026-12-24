// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/async/cancel.hpp>
#include <cx/http/exchange.hpp>
#include <cstddef>
#include <functional>
#include <optional>
#include <stop_token>
#include <string_view>
#include <utility>
#include <vector>
#endif

namespace cx::http {

enum class FailurePolicy {
    stop_on_first,
    continue_on_failure,
};

enum class ServeStopReason {
    max_requests_reached,
    max_failures_reached,
    failure_policy_stopped,
    stop_requested,
    deadline_expired,
    callback_stopped,
};

[[nodiscard]] constexpr std::string_view to_string(FailurePolicy policy) noexcept {
    switch (policy) {
        case FailurePolicy::stop_on_first: return "stop_on_first";
        case FailurePolicy::continue_on_failure: return "continue_on_failure";
    }
    return "unknown";
}

[[nodiscard]] constexpr std::string_view to_string(ServeStopReason reason) noexcept {
    switch (reason) {
        case ServeStopReason::max_requests_reached: return "max_requests_reached";
        case ServeStopReason::max_failures_reached: return "max_failures_reached";
        case ServeStopReason::failure_policy_stopped: return "failure_policy_stopped";
        case ServeStopReason::stop_requested: return "stop_requested";
        case ServeStopReason::deadline_expired: return "deadline_expired";
        case ServeStopReason::callback_stopped: return "callback_stopped";
    }
    return "unknown";
}

struct ServeManyOptions {
    ServerOptions server{};
    std::size_t max_requests = 64;
    std::size_t max_failures = 1;
    FailurePolicy failure_policy = FailurePolicy::stop_on_first;
    cx::async::Cancellation cancellation{};
    std::stop_token stop_token{};
    std::function<bool()> should_stop{};
};

struct ServeFailure {
    std::size_t attempt_index = 0;
    bool accepted = false;
    ExchangeError error;
};

struct ServeResult {
    std::size_t attempted = 0;
    std::size_t accepted = 0;
    std::size_t completed = 0;
    std::size_t failed = 0;
    ServeStopReason stop_reason = ServeStopReason::max_requests_reached;
    std::optional<cx::async::StopReason> async_stop_reason{};
    std::vector<ServeFailure> failures{};

    [[nodiscard]] bool ok() const noexcept { return failed == 0; }
    [[nodiscard]] bool has_failures() const noexcept { return failed != 0; }
    [[nodiscard]] const ExchangeError* last_error() const noexcept {
        return failures.empty() ? nullptr : &failures.back().error;
    }
};

// Executes at most options.max_requests synchronous serve_one iterations on the
// caller-owned listener and handler. Stop tokens, deadlines, and should_stop are
// checked between requests only; blocked accept/read calls inside serve_one are
// not aborted or asynchronously cancelled.
[[nodiscard]] inline ServeResult serve_many(
    net::Listener& listener,
    const Handler& handler,
    ServeManyOptions options = {}) {
    ServeResult result{};

    while (result.attempted < options.max_requests) {
        if (options.cancellation.token.stop_requested()) {
            result.stop_reason = ServeStopReason::stop_requested;
            result.async_stop_reason = options.cancellation.token.reason();
            break;
        }
        if (options.stop_token.stop_requested()) {
            result.stop_reason = ServeStopReason::stop_requested;
            break;
        }
        if (options.cancellation.deadline.expired()) {
            result.stop_reason = ServeStopReason::deadline_expired;
            break;
        }
        if (options.should_stop && options.should_stop()) {
            result.stop_reason = ServeStopReason::callback_stopped;
            break;
        }

        const std::size_t attempt_index = result.attempted;
        auto exchange = serve_one(listener, handler, options.server);
        ++result.attempted;

        if (exchange) {
            ++result.accepted;
            ++result.completed;
            continue;
        }

        ExchangeError error = exchange.error();
        const bool was_accepted = error.code != ExchangeErrorCode::accept;
        if (was_accepted) {
            ++result.accepted;
        }
        ++result.failed;
        result.failures.push_back(ServeFailure{
            .attempt_index = attempt_index,
            .accepted = was_accepted,
            .error = std::move(error),
        });

        if (options.failure_policy == FailurePolicy::stop_on_first) {
            result.stop_reason = ServeStopReason::failure_policy_stopped;
            break;
        }
        if (result.failed >= options.max_failures) {
            result.stop_reason = ServeStopReason::max_failures_reached;
            break;
        }
    }

    return result;
}

} // namespace cx::http
