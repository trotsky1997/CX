// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "local_request_context.hpp"
#include "../logging/logger.hpp"

#include <cstddef>
#include <cstdint>

namespace cx::ipc {

// Per-call statistics. A filtered event is not a delivery failure.
struct RequestLogStats {
    std::uint64_t operation_id = 0;
    std::size_t attempted = 0;
    std::size_t filtered = 0;
    std::size_t accepted = 0;
    std::size_t delivered = 0;
    std::size_t failed_events = 0;
    std::size_t sink_failures = 0;
};

// Execute on the context's owning thread. The caller retains ownership of the
// context, logger and stats, and must not share stats during execution.
// The operation ID correlates both events even when no IPC request ID exists.
// Logging failures are recorded in stats and never replace the completion.
[[nodiscard]] LocalRequestContext::Completion execute_logged(
    LocalRequestContext& context, logging::Logger& logger,
    RequestLogStats& stats, BatchRequest request,
    LocalRequestContext::Clock::time_point deadline,
    std::stop_token stop = {},
    LocalRequestContext::Milliseconds cancel_timeout = LocalRequestContext::Milliseconds{100},
    std::size_t max_notifications = 1024);

} // namespace cx::ipc
