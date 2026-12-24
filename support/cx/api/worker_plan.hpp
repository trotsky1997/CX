// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/runner.hpp>

#include <chrono>
#include <cstddef>
#include <expected>
#include <string>
#include <vector>

namespace cx::api {

enum class WorkerBindStrategy {
    per_worker,
    shared_listener
};

// Environment entries describe the complete environment of each child.
struct WorkerEnvironmentEntry {
    std::string name;
    std::string value;
};

// Shared by the cooperative IPC owner and manifest adapter.
inline constexpr std::size_t max_worker_control_workers = 256;

struct WorkerProgram {
    std::string executable;
    // Arguments following the executable name. Each entry is one argument.
    std::vector<std::string> arguments;
    std::vector<WorkerEnvironmentEntry> environment;
    // Empty retains the caller's working directory. Otherwise an absolute UTF-8 path.
    std::string working_directory;
};

struct WorkerPlanOptions {
    // Number of processes. RunnerOptions::workers remains the per-server limit.
    std::size_t process_count = 1;
    WorkerBindStrategy bind_strategy = WorkerBindStrategy::per_worker;
    std::chrono::milliseconds shutdown_budget{5000};
};

struct WorkerInvocation {
    // Zero-based index in the owning plan.
    std::size_t index;
    RunnerRequest request;
    ServerOptions server_options;
    WorkerProgram program;
    WorkerBindStrategy bind_strategy;
    std::chrono::milliseconds shutdown_budget;
};

enum class WorkerPlanErrorCode {
    invalid_process_count,
    invalid_shutdown_budget,
    invalid_runner_options,
    invalid_executable,
    invalid_argument,
    invalid_environment,
    duplicate_environment_name,
    unsupported_bind_strategy
};

struct WorkerPlanError {
    WorkerPlanErrorCode code;
    std::string detail;
};

class WorkerPlan {
    WorkerBindStrategy bind_strategy_;
    std::chrono::milliseconds shutdown_budget_;
    std::vector<WorkerInvocation> workers_;

    WorkerPlan(WorkerBindStrategy strategy, std::chrono::milliseconds budget,
               std::vector<WorkerInvocation> workers);

    friend std::expected<WorkerPlan, WorkerPlanError>
    make_worker_plan(const RunnerRequest&, const WorkerProgram&, WorkerPlanOptions);

public:
    [[nodiscard]] WorkerBindStrategy bind_strategy() const noexcept;
    [[nodiscard]] std::chrono::milliseconds shutdown_budget() const noexcept;
    [[nodiscard]] const std::vector<WorkerInvocation>& workers() const noexcept;
};

// Produces owning data only. No process is started and no socket is opened.
// The caller supplies the executable, argument boundaries and environment.
// No shell expansion, executable lookup or implicit environment inheritance occurs.
//
// per_worker requests independent binds to the configured endpoint. It does not
// enable port reuse or guarantee that multiple binds will succeed. Port zero
// permits independently assigned ports. shared_listener requires listener
// transfer or inheritance, which this API does not support.
//
// Each invocation retains the runner configuration. An eventual launcher must
// arrange for its executable to consume that configuration and worker index.
// The shutdown budget is metadata for the caller to enforce.
[[nodiscard]] std::expected<WorkerPlan, WorkerPlanError>
make_worker_plan(const RunnerRequest& request, const WorkerProgram& program,
                 WorkerPlanOptions options = {});

} // namespace cx::api
