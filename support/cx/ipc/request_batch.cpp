// SPDX-License-Identifier: Apache-2.0
#include "request_batch.hpp"

#include <algorithm>
#include <chrono>
#include <utility>

namespace cx::ipc {

const Frame* BatchResult::find(std::uint64_t id) const noexcept {
    const auto it = std::find_if(replies.begin(), replies.end(),
                                 [id](const BatchReply& reply) { return reply.id == id; });
    return it != replies.end() && it->frame ? &*it->frame : nullptr;
}

BatchResult RequestBatch::exchange(RequestMultiplexer& multiplexer,
                                   std::vector<BatchRequest> requests,
                                   std::chrono::milliseconds deadline,
                                   std::stop_token stop,
                                   NotificationHandler on_notification,
                                   std::chrono::milliseconds cancel_timeout, std::size_t max_notifications) {
    using Clock = std::chrono::steady_clock;
    BatchResult result;
    result.replies.reserve(requests.size());

    const auto nonnegative_deadline = std::max(deadline, std::chrono::milliseconds::zero());
    const auto end = Clock::now() + nonnegative_deadline;
    auto remaining = [&]() -> std::chrono::milliseconds {
        const auto now = Clock::now();
        if (now >= end) return std::chrono::milliseconds::zero();
        return std::chrono::ceil<std::chrono::milliseconds>(end - now);
    };

    for (auto& request : requests) {
        if (stop.stop_requested()) {
            result.stopped = true;
            break;
        }
        const auto left = remaining();
        if (left == std::chrono::milliseconds::zero()) {
            result.timed_out = true;
            break;
        }
        const auto send_timeout = std::min(std::max(request.timeout, std::chrono::milliseconds::zero()), left);
        auto submitted = multiplexer.submit(request.format, std::move(request.payload), send_timeout, stop);
        if (!submitted) {
            result.error = submitted.error();
            break;
        }
        result.replies.push_back(BatchReply{submitted.value(), std::nullopt});
    }

    auto has_unfinished = [&]() {
        return std::any_of(result.replies.begin(), result.replies.end(),
                           [](const BatchReply& reply) { return !reply.frame; });
    };

    while (!result.error && has_unfinished()) {
        if (stop.stop_requested()) {
            result.stopped = true;
            break;
        }
        const auto left = remaining();
        if (left == std::chrono::milliseconds::zero()) {
            result.timed_out = true;
            break;
        }
        auto pumped = multiplexer.pump(left, stop);
        if (!pumped) {
            if (pumped.error().code == ErrorCode::timeout) continue;
            if (pumped.error().code == ErrorCode::interrupted && stop.stop_requested()) {
                result.stopped = true;
                break;
            }
            result.error = pumped.error();
            break;
        }
        if (!pumped.value()) continue;
        auto event = std::move(*pumped.value());
        if (event.kind == RequestMultiplexer::Event::Kind::notification) {
            if (event.notification) {
                if (result.notifications.size() >= max_notifications) {
                    result.error = Error{ErrorCode::limit, "request batch", "notification limit reached"};
                    break;
                }
                result.notifications.push_back(std::move(*event.notification));
                if (on_notification) try { on_notification(result.notifications.back()); }
                catch (...) {
                    result.error = Error{ErrorCode::system, "request batch", "notification handler failed"};
                    break;
                }
            }
            continue;
        }
        const auto it = std::find_if(result.replies.begin(), result.replies.end(),
                                     [&](const BatchReply& reply) { return reply.id == event.id; });
        if (it != result.replies.end()) {
            it->frame = multiplexer.take(event.id);
        } else {
            result.unrelated_reply_ids.push_back(event.id);
        }
    }

    // A failed submit, stop, or deadline leaves already-submitted requests
    // outstanding. Cancel each one while the transport is still usable.
    if (result.error || result.stopped || result.timed_out) {
        for (const auto& reply : result.replies) {
            if (reply.frame) continue;
            auto cancelled = multiplexer.cancel(reply.id, cancel_timeout);
            if (!cancelled && !result.error) result.error = cancelled.error();
        }
    }
    return result;
}

} // namespace cx::ipc
