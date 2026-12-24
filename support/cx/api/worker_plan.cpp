// SPDX-License-Identifier: Apache-2.0
#include <cx/api/worker_plan.hpp>

#include <algorithm>
#include <utility>

namespace cx::api {
namespace {

bool contains_nul(const std::string& value) {
    return value.find('\0') != std::string::npos;
}

std::unexpected<WorkerPlanError> fail(WorkerPlanErrorCode code, const char* detail) {
    return std::unexpected(WorkerPlanError{code, detail});
}

ServerOptions server_options_from(const RunnerOptions& runner) {
    ServerOptions options;
    options.max_accepted = runner.max_connections;
    options.max_in_flight = runner.workers;
    options.connection.read_timeout = runner.io_timeout;
    options.connection.write_timeout = runner.io_timeout;
    options.connection.max_requests_per_connection=runner.max_requests_per_connection;
    options.connection.protocol=runner.protocol;
    options.connection.body.max_decoded_bytes=runner.max_request_bytes;
    options.connection.max_response_bytes=runner.max_response_bytes;
    options.connection.head.max_head_bytes=runner.max_head_bytes;
    options.connection.head.max_fields=runner.max_header_fields;
    return options;
}

} // namespace

WorkerPlan::WorkerPlan(WorkerBindStrategy strategy, std::chrono::milliseconds budget,
                       std::vector<WorkerInvocation> workers)
    : bind_strategy_(strategy), shutdown_budget_(budget), workers_(std::move(workers)) {}

WorkerBindStrategy WorkerPlan::bind_strategy() const noexcept {
    return bind_strategy_;
}

std::chrono::milliseconds WorkerPlan::shutdown_budget() const noexcept {
    return shutdown_budget_;
}

const std::vector<WorkerInvocation>& WorkerPlan::workers() const noexcept {
    return workers_;
}

std::expected<WorkerPlan, WorkerPlanError>
make_worker_plan(const RunnerRequest& request, const WorkerProgram& program,
                 WorkerPlanOptions options) {
    if (options.bind_strategy != WorkerBindStrategy::per_worker)
        return fail(WorkerPlanErrorCode::unsupported_bind_strategy,
                    "Shared listener transfer is unsupported");
    if (options.process_count == 0)
        return fail(WorkerPlanErrorCode::invalid_process_count,
                    "Process count must be positive");
    if (options.shutdown_budget.count() < 0)
        return fail(WorkerPlanErrorCode::invalid_shutdown_budget,
                    "Shutdown budget must be nonnegative");

    const auto& runner = request.options;
    if (request.emit_openapi || request.emit_openapi_client ||
        runner.workers == 0 || runner.max_connections == 0 ||
        runner.io_timeout.count() <= 0 || runner.max_requests_per_connection == 0 ||
        runner.max_request_bytes == 0 || runner.max_response_bytes == 0 ||
        runner.max_head_bytes == 0 || runner.max_header_fields == 0 ||
        runner.listen_backlog <= 0 ||
        (runner.protocol != http::ServerProtocol::http1 &&
         runner.protocol != http::ServerProtocol::http2_prior_knowledge))
        return fail(WorkerPlanErrorCode::invalid_runner_options,
                    "A worker requires valid server options and a serving request");

    if (program.executable.empty() || contains_nul(program.executable))
        return fail(WorkerPlanErrorCode::invalid_executable,
                    "Executable must be nonempty and contain no NUL");
    for (const auto& argument : program.arguments) {
        if (contains_nul(argument))
            return fail(WorkerPlanErrorCode::invalid_argument,
                        "Arguments must contain no NUL");
    }

    if (contains_nul(program.working_directory))
        return fail(WorkerPlanErrorCode::invalid_argument, "Working directory must contain no NUL");

    // Sort a copy for deterministic environment order and duplicate detection.
    auto normalized = program;
    for (const auto& entry : normalized.environment) {
        if (entry.name.empty() || contains_nul(entry.name) ||
            entry.name.find('=') != std::string::npos || contains_nul(entry.value))
            return fail(WorkerPlanErrorCode::invalid_environment,
                        "Environment names must be nonempty and contain no '=' or NUL; values must contain no NUL");
    }
    auto& environment = normalized.environment;
    std::sort(environment.begin(), environment.end(),
              [](const auto& a, const auto& b) { return a.name < b.name; });
    if (std::adjacent_find(environment.begin(), environment.end(),
                           [](const auto& a, const auto& b) { return a.name == b.name; }) != environment.end())
        return fail(WorkerPlanErrorCode::duplicate_environment_name,
                    "Environment names must be unique");

    std::vector<WorkerInvocation> workers;
    if (options.process_count > workers.max_size())
        return fail(WorkerPlanErrorCode::invalid_process_count,
                    "Process count exceeds container capacity");
    workers.reserve(options.process_count);
    const auto server = server_options_from(runner);
    for (std::size_t index = 0; index < options.process_count; ++index) {
        workers.push_back(WorkerInvocation{index, request, server, normalized,
                                           options.bind_strategy, options.shutdown_budget});
    }
    return WorkerPlan(options.bind_strategy, options.shutdown_budget, std::move(workers));
}

} // namespace cx::api
