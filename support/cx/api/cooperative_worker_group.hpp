// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/worker_process.hpp>
#include <cx/api/worker_ipc_control.hpp>
#include <cx/api/worker_endpoint.hpp>

#include <chrono>
#include <cstddef>
#include <expected>
#include <functional>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

namespace cx::api {

// Reserved in the complete child environment. Each child receives the group
// prefix and the worker index supplied by make_worker_commands.

struct CooperativeWorkerGroupReport {
    std::vector<std::size_t> ready_indices;
    std::vector<WorkerBoundEndpoint> ready_endpoints;
    // True when the parent attempted to signal the cooperative stop event.
    bool stop_requested = false;
    // True when the shared startup deadline expired before all workers were ready.
    bool startup_timed_out = false;
    // True when the shutdown budget expired and capture cancellation was requested.
    bool forced = false;
    // IPC or readiness callback failure, if any. Captures are still joined.
    std::optional<std::string> control_error;
    std::expected<std::vector<WorkerProcessResult>, WorkerProcessError> captures;
};

// Synchronously owns the supplied local worker processes and their captures.
// Prefix must be unique among concurrently active groups. The startup timeout
// applies to the entire group. Readiness callbacks run on the calling thread.
// Caller cancellation and startup timeout signal cooperative shutdown first.
// After shutdown_budget, remaining captures are cancelled and joined.
// A successful return contains the observed process results, including failures
// and nonzero exit statuses. Invalid input or failure to create the control
// owner returns an error before any child is launched.
[[nodiscard]] std::expected<CooperativeWorkerGroupReport, WorkerProcessError>
run_cooperative_worker_group(
    const WorkerPlan& plan, std::string_view prefix,
    std::chrono::milliseconds startup_timeout, std::stop_token stop = {},
    std::function<void(std::size_t)> on_ready = {},
    std::function<void(std::size_t, const net::Endpoint&)> on_bound = {});

} // namespace cx::api
