// SPDX-License-Identifier: Apache-2.0
#include "request_pipeline_context.hpp"

#include <algorithm>
#include <utility>

namespace cx::ipc {

const Frame* PipelineResult::find(std::uint64_t id) const noexcept {
    for (const auto& reply : replies) {
        if (reply.id == id && reply.frame) return &*reply.frame;
    }
    return nullptr;
}

PipelineResult RequestPipelineContext::exchange(
    std::vector<BatchRequest> requests, std::chrono::milliseconds deadline,
    std::stop_token stop, std::chrono::milliseconds cancel_timeout,
    std::size_t max_notifications) {
    using Clock = std::chrono::steady_clock;
    using Milliseconds = std::chrono::milliseconds;
    struct Pending {
        std::uint64_t id;
        Clock::time_point started;
        Milliseconds timeout;
        bool done = false;
    };

    PipelineResult result;
    if (deadline <= Milliseconds::zero() || cancel_timeout < Milliseconds::zero()) {
        result.failure = PipelineFailure::invalid_timeout;
        return result;
    }
    for (const auto& request : requests) {
        if (request.timeout <= Milliseconds::zero()) {
            result.failure = PipelineFailure::invalid_timeout;
            return result;
        }
    }
    if (multiplexer_.pending() != 0 || multiplexer_.retained() != 0 || !multiplexer_.open()) {
        result.failure = PipelineFailure::submit_failed;
        return result;
    }

    const auto started = Clock::now();
    auto remaining = [](Clock::time_point start, Milliseconds timeout) {
        const auto elapsed = std::chrono::duration_cast<Milliseconds>(Clock::now() - start);
        return elapsed >= timeout ? Milliseconds::zero() : timeout - elapsed;
    };
    std::vector<Pending> pending;
    pending.reserve(requests.size());
    result.replies.reserve(requests.size());

    for (auto& request : requests) {
        if (stop.stop_requested()) {
            result.failure = PipelineFailure::stopped;
            break;
        }
        const auto left = remaining(started, deadline);
        if (left == Milliseconds::zero()) {
            result.failure = PipelineFailure::deadline;
            break;
        }
        const auto submitted_at = Clock::now();
        auto submitted = multiplexer_.submit(request.format, std::move(request.payload),
                                             std::min(left, request.timeout), stop);
        if (!submitted) {
            result.failure = stop.stop_requested() ? PipelineFailure::stopped
                                                  : PipelineFailure::submit_failed;
            break;
        }
        const auto id = submitted.value();
        pending.push_back({id, submitted_at, request.timeout});
        result.replies.push_back({id, std::nullopt});
    }

    std::size_t outstanding = pending.size();
    while (result.failure == PipelineFailure::none && outstanding != 0) {
        if (stop.stop_requested()) {
            result.failure = PipelineFailure::stopped;
            break;
        }
        auto left = remaining(started, deadline);
        if (left == Milliseconds::zero()) {
            result.failure = PipelineFailure::deadline;
            break;
        }
        for (const auto& entry : pending) {
            if (entry.done) continue;
            const auto request_left = remaining(entry.started, entry.timeout);
            if (request_left == Milliseconds::zero()) {
                result.failure = PipelineFailure::request_timeout;
                break;
            }
            left = std::min(left, request_left);
        }
        if (result.failure != PipelineFailure::none) break;

        auto event = multiplexer_.pump(left, stop);
        if (!event) {
            if (stop.stop_requested()) result.failure = PipelineFailure::stopped;
            else if (remaining(started, deadline) == Milliseconds::zero())
                result.failure = PipelineFailure::deadline;
            else {
                for (const auto& entry : pending) {
                    if (!entry.done && remaining(entry.started, entry.timeout) == Milliseconds::zero()) {
                        result.failure = PipelineFailure::request_timeout;
                        break;
                    }
                }
                if (result.failure == PipelineFailure::none) result.failure = PipelineFailure::pump_failed;
            }
            break;
        }
        if (!event.value()) continue;
        auto& next = *event.value();
        if (next.kind == RequestMultiplexer::Event::Kind::notification) {
            if (!next.notification) {
                result.failure = PipelineFailure::pump_failed;
            } else if (result.notifications.size() >= max_notifications) {
                result.failure = PipelineFailure::notification_limit;
            } else {
                result.notifications.push_back(std::move(*next.notification));
            }
            continue;
        }
        const auto it = std::find_if(pending.begin(), pending.end(), [&](const Pending& entry) {
            return entry.id == next.id && !entry.done;
        });
        if (it == pending.end()) {
            result.failure = PipelineFailure::unexpected_reply;
            break;
        }
        auto frame = multiplexer_.take(next.id);
        if (!frame) {
            result.failure = PipelineFailure::missing_reply;
            break;
        }
        const auto index = static_cast<std::size_t>(it - pending.begin());
        result.replies[index].frame = std::move(frame);
        it->done = true;
        --outstanding;
    }

    // Do not pass the cancelled stop token to cleanup. A failed cancel is
    // reported even when the exchange already has a different failure.
    for (const auto& entry : pending) {
        if (entry.done) continue;
        if (auto frame = multiplexer_.take(entry.id)) {
            const auto index = static_cast<std::size_t>(&entry - pending.data());
            result.replies[index].frame = std::move(frame);
        } else if (!multiplexer_.cancel(entry.id, cancel_timeout)) {
            result.cancellation_failed = true;
        }
    }
    return result;
}

} // namespace cx::ipc
