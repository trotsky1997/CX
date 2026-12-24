// SPDX-License-Identifier: Apache-2.0
#include <cx/api/worker_plan.hpp>

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>
#include <utility>

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void test_owned_invocations() {
    using namespace cx::api;
    using namespace std::chrono_literals;

    RunnerRequest request;
    request.options.workers = 7;
    request.options.max_connections = 123;
    request.options.io_timeout = 2300ms;
    request.options.max_requests_per_connection = 4;
    WorkerProgram program{"/local/bin/api-server", {"--name", "two words", "", "a&b"},
                          {{"Z_MODE", "local"}, {"A_MODE", "test=value"}}};
    WorkerPlanOptions options;
    options.process_count = 3;
    options.shutdown_budget = 875ms;
    auto result = make_worker_plan(request, program, options);
    require(result.has_value(), "Expected a valid plan");

    request.options.workers = 1;
    program.executable.clear();
    program.arguments.clear();
    program.environment.clear();
    const auto& plan = *result;
    require(plan.bind_strategy() == WorkerBindStrategy::per_worker, "Bind strategy");
    require(plan.shutdown_budget() == 875ms, "Plan shutdown budget");
    require(plan.workers().size() == 3, "Process count");
    for (std::size_t i = 0; i < plan.workers().size(); ++i) {
        const auto& worker = plan.workers()[i];
        require(worker.index == i, "Deterministic worker index");
        require(worker.request.options.workers == 7, "Owned runner request");
        require(worker.request.options.max_requests_per_connection == 4, "Runner request limit retained");
        require(worker.server_options.max_accepted == 123, "Accepted limit");
        require(worker.server_options.max_in_flight == 7, "In-flight limit");
        require(worker.server_options.connection.read_timeout == 2300ms, "Read timeout");
        require(worker.server_options.connection.write_timeout == 2300ms, "Write timeout");
        require(worker.program.executable == "/local/bin/api-server", "Owned executable");
        require(worker.program.arguments.size() == 4, "Argument count");
        require(worker.program.arguments[1] == "two words", "Argument boundaries");
        require(worker.program.arguments[2].empty(), "Empty argument preserved");
        require(worker.program.arguments[3] == "a&b", "Literal argument preserved");
        require(worker.program.environment.size() == 2, "Environment count");
        require(worker.program.environment[0].name == "A_MODE", "Environment order");
        require(worker.program.environment[0].value == "test=value", "Environment value");
        require(worker.bind_strategy == WorkerBindStrategy::per_worker, "Worker bind strategy");
        require(worker.shutdown_budget == 875ms, "Worker shutdown budget");
    }
}

void test_invalid_inputs() {
    using namespace cx::api;
    using namespace std::chrono_literals;
    const RunnerRequest request;
    const WorkerProgram program{"/local/bin/api-server", {}, {}};
    auto expect_error = [](const auto& result, WorkerPlanErrorCode code) {
        require(!result.has_value(), "Expected a plan error");
        require(result.error().code == code, "Unexpected plan error code");
    };

    WorkerPlanOptions options;
    options.process_count = 0;
    expect_error(make_worker_plan(request, program, options), WorkerPlanErrorCode::invalid_process_count);
    options.process_count = 1;
    options.shutdown_budget = -1ms;
    expect_error(make_worker_plan(request, program, options), WorkerPlanErrorCode::invalid_shutdown_budget);
    options.shutdown_budget = 0ms;
    require(make_worker_plan(request, program, options).has_value(), "Zero budget is permitted");
    options.bind_strategy = WorkerBindStrategy::shared_listener;
    expect_error(make_worker_plan(request, program, options), WorkerPlanErrorCode::unsupported_bind_strategy);

    auto bad_program = program;
    bad_program.executable.clear();
    expect_error(make_worker_plan(request, bad_program), WorkerPlanErrorCode::invalid_executable);
    bad_program = program;
    bad_program.executable = std::string("a\0b", 3);
    expect_error(make_worker_plan(request, bad_program), WorkerPlanErrorCode::invalid_executable);
    bad_program = program;
    bad_program.arguments.emplace_back("a\0b", 3);
    expect_error(make_worker_plan(request, bad_program), WorkerPlanErrorCode::invalid_argument);
    bad_program = program;
    bad_program.environment = {{"", "value"}};
    expect_error(make_worker_plan(request, bad_program), WorkerPlanErrorCode::invalid_environment);
    bad_program.environment = {{"A=B", "value"}};
    expect_error(make_worker_plan(request, bad_program), WorkerPlanErrorCode::invalid_environment);
    bad_program.environment = {{"A", std::string("a\0b", 3)}};
    expect_error(make_worker_plan(request, bad_program), WorkerPlanErrorCode::invalid_environment);
    bad_program.environment = {{"B", "1"}, {"A", "2"}, {"B", "3"}};
    expect_error(make_worker_plan(request, bad_program), WorkerPlanErrorCode::duplicate_environment_name);

    auto bad_request = request;
    bad_request.emit_openapi = true;
    expect_error(make_worker_plan(bad_request, program), WorkerPlanErrorCode::invalid_runner_options);
    bad_request = request;
    bad_request.options.workers = 0;
    expect_error(make_worker_plan(bad_request, program), WorkerPlanErrorCode::invalid_runner_options);
}

} // namespace

int main() {
    test_owned_invocations();
    test_invalid_inputs();
    return EXIT_SUCCESS;
}
