// SPDX-License-Identifier: Apache-2.0
#include "request_logging.hpp"

#include <atomic>
#include <chrono>
#include <string>
#include <utility>
#include <vector>

namespace cx::ipc {
namespace {

std::atomic<std::uint64_t> next_operation_id{1};

const char* status_name(LocalRequestContext::Status status) noexcept {
    using S = LocalRequestContext::Status;
    switch (status) {
    case S::completed: return "completed";
    case S::cancelled: return "cancelled";
    case S::deadline: return "deadline";
    case S::request_timeout: return "request_timeout";
    case S::invalid_timeout: return "invalid_timeout";
    case S::submit_failed: return "submit_failed";
    case S::pump_failed: return "pump_failed";
    case S::unexpected_reply: return "unexpected_reply";
    case S::missing_reply: return "missing_reply";
    case S::notification_limit: return "notification_limit";
    case S::cancel_failed: return "cancel_failed";
    case S::already_used: return "already_used";
    }
    return "unknown";
}

// Everything involved in constructing and delivering an event is isolated
// from the request path, including allocation and exceptions from sinks.
void record(logging::Logger& logger, RequestLogStats& stats, bool begin,
            const LocalRequestContext::Completion* completion,
            std::uint64_t elapsed_us) noexcept {
    ++stats.attempted;
    try {
        if (!logger.enabled(logging::Level::info)) {
            ++stats.filtered;
            return;
        }
        std::vector<logging::Field> fields;
        fields.push_back({"operation", std::string("local_request")});
        fields.push_back({"operation_id", stats.operation_id});
        if (begin) {
            fields.push_back({"status", std::string("begin")});
        } else {
            fields.push_back({"status", std::string(completion ? status_name(completion->status) : "exception")});
            fields.push_back({"elapsed_us", elapsed_us});
            if (completion) {
                if (completion->id) fields.push_back({"request_id", *completion->id});
                fields.push_back({"notification_count", static_cast<std::uint64_t>(completion->notifications.size())});
                fields.push_back({"complete", completion->complete()});
                fields.push_back({"cancelled", completion->status == LocalRequestContext::Status::cancelled});
                fields.push_back({"cancellation_failed", completion->cancellation_failed});
            }
        }
        auto result = logger.log(logging::Level::info, "cx.ipc.request",
                                 begin ? "request begin" : "request end", fields);
        if (!result) {
            ++stats.failed_events;
            return;
        }
        const auto& delivery = result.value();
        if (!delivery.accepted) {
            ++stats.filtered;
            return;
        }
        ++stats.accepted;
        stats.delivered += delivery.delivered;
        stats.sink_failures += delivery.failures.size();
        if (!delivery.failures.empty()) ++stats.failed_events;
    } catch (...) {
        ++stats.failed_events;
    }
}

std::uint64_t elapsed_microseconds(LocalRequestContext::Clock::time_point start) noexcept {
    const auto elapsed = LocalRequestContext::Clock::now() - start;
    if (elapsed <= LocalRequestContext::Clock::duration::zero()) return 0;
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count());
}

} // namespace

LocalRequestContext::Completion execute_logged(
    LocalRequestContext& context, logging::Logger& logger,
    RequestLogStats& stats, BatchRequest request,
    LocalRequestContext::Clock::time_point deadline, std::stop_token stop,
    LocalRequestContext::Milliseconds cancel_timeout, std::size_t max_notifications) {
    stats = {};
    stats.operation_id = next_operation_id.fetch_add(1, std::memory_order_relaxed);
    const auto start = LocalRequestContext::Clock::now();
    record(logger, stats, true, nullptr, 0);
    try {
        auto completion = context.execute(std::move(request), deadline, stop,
                                          cancel_timeout, max_notifications);
        record(logger, stats, false, &completion, elapsed_microseconds(start));
        return completion;
    } catch (...) {
        record(logger, stats, false, nullptr, elapsed_microseconds(start));
        throw;
    }
}

} // namespace cx::ipc
