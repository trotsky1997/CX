// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/worker_plan.hpp>
#include <cx/app/capture.hpp>

#include <cstddef>
#include <expected>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

namespace cx::api {

// Reserved in the explicit child environment. Its value is the decimal,
// zero-based worker index. Caller entries with this name are rejected.
inline constexpr const char* worker_index_environment = "CX_API_WORKER_INDEX";

struct WorkerProcessError {
    std::string detail;
};

// Arguments supplied by WorkerProgram precede the generated runner options.
// The executable must be an absolute path. Each argument remains a single
// argument, and the supplied environment is complete and is never inherited.
// Multiple independent workers require port zero.
[[nodiscard]] std::expected<std::vector<app::ProcessCommand>, WorkerProcessError>
make_worker_commands(const WorkerPlan& plan);

struct WorkerProcessResult {
    std::size_t index;
    // Empty when cancellation or a thread launch failure prevented this
    // worker from starting. A launched worker reports the actual capture result.
    std::optional<std::expected<app::CapturedProcess, app::CaptureError>> capture;
};

// Synchronously owns and joins all capture threads and their child processes.
// A capture error stops the group. A nonzero child exit is reported as a status.
// Stop requests terminate owned children through run_capture. No readiness or
// graceful shutdown protocol is implied. Each stream is independently bounded.
[[nodiscard]] std::expected<std::vector<WorkerProcessResult>, WorkerProcessError>
run_worker_processes(const WorkerPlan& plan, std::stop_token stop = {});

// Internal shared capture engine. Commands are in worker-index order.
namespace detail {
[[nodiscard]] std::expected<std::vector<WorkerProcessResult>, WorkerProcessError>
run_worker_commands(const std::vector<app::ProcessCommand>& commands, std::stop_token stop);
}

} // namespace cx::api
