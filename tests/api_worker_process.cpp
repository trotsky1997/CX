// SPDX-License-Identifier: Apache-2.0
#include <cx/api/worker_process.hpp>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

std::string bytes_as_string(const cx::Buffer& buffer) {
    std::string result;
    for (auto byte : buffer.bytes())
        result.push_back(static_cast<char>(std::to_integer<unsigned char>(byte)));
    return result;
}

int helper_main(int argc, char** argv) {
    if (argc < 5 || std::string_view(argv[2]) != "two words" ||
        std::string_view(argv[3]) != "" || std::string_view(argv[4]) != "a&b")
        return 90;
    const char* value = std::getenv("CX_TEST_VALUE");
    const char* index = std::getenv(cx::api::worker_index_environment);
    if (!value || !index || std::string_view(value) != "value with spaces=1") return 91;
    std::vector<std::string_view> arguments;
    for (int i = 5; i < argc; ++i) arguments.emplace_back(argv[i]);
    auto parsed = cx::api::parse_runner_arguments(arguments);
    if (!parsed || parsed->options.endpoint.port() != 0 ||
        parsed->options.workers != 3 || parsed->options.max_connections != 37 ||
        parsed->options.io_timeout != std::chrono::milliseconds(1234) ||
        parsed->options.max_requests_per_connection != 4 ||
        parsed->options.max_request_bytes != 12345 ||
        parsed->options.max_response_bytes != 23456 ||
        parsed->options.max_head_bytes != 4096 ||
        parsed->options.max_header_fields != 20 || parsed->options.listen_backlog != 42)
        return 92;
    std::cout << "worker=" << index << "\nvalue=" << value << '\n';
    std::cerr << "helper stderr\n";
    return 23;
}

std::string executable_path(const char* argv0) {
    std::error_code error;
    const auto path = std::filesystem::absolute(std::filesystem::path(argv0), error);
    require(!error, "Cannot resolve test executable");
    const auto utf8 = path.u8string();
    return std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size());
}

cx::api::RunnerRequest make_request() {
    cx::api::RunnerRequest request;
    request.options.endpoint = cx::net::Endpoint::from_ipv4(
        {std::byte{127}, std::byte{0}, std::byte{0}, std::byte{1}}, 0);
    request.options.workers = 3;
    request.options.max_connections = 37;
    request.options.io_timeout = std::chrono::milliseconds(1234);
    request.options.max_requests_per_connection = 4;
    request.options.max_request_bytes = 12345;
    request.options.max_response_bytes = 23456;
    request.options.max_head_bytes = 4096;
    request.options.max_header_fields = 20;
    request.options.listen_backlog = 42;
    return request;
}

void test_children(const std::string& executable) {
    using namespace cx::api;
    auto request = make_request();
    WorkerProgram program{executable, {"--helper", "two words", "", "a&b"},
                          {{"CX_TEST_VALUE", "value with spaces=1"}}};
    WorkerPlanOptions options;
    options.process_count = 2;
    auto plan = make_worker_plan(request, program, options);
    require(plan.has_value(), "Expected valid worker plan");
    auto commands = make_worker_commands(*plan);
    require(commands && commands->size() == 2, "Expected two commands");
    require((*commands)[0].executable.utf8() == executable, "Executable path preserved");
    require((*commands)[0].argv[2].empty(), "Empty argument preserved");
    require((*commands)[0].environment && (*commands)[0].environment->size() == 2,
            "Explicit environment and index");
    auto results = run_worker_processes(*plan);
    require(results && results->size() == 2, "Expected two results");
    #ifdef _WIN32
    const std::string newline = "\r\n";
    #else
    const std::string newline = "\n";
    #endif
    for (std::size_t i = 0; i < results->size(); ++i) {
        const auto& result = (*results)[i];
        require(result.index == i && result.capture && result.capture->has_value(),
                "Expected successful capture");
        const auto& capture = **result.capture;
        require(capture.status.exited() && capture.status.value == 23, "Actual child exit status");
        require(!capture.cancelled && !capture.stdout_truncated && !capture.stderr_truncated,
                "Unexpected cancellation or truncation");
        require(bytes_as_string(capture.stdout_bytes) ==
                    "worker=" + std::to_string(i) + newline + "value=value with spaces=1" + newline,
                "Child stdout and environment");
        require(bytes_as_string(capture.stderr_bytes) == "helper stderr" + newline, "Child stderr");
    }
    std::stop_source stopped;
    stopped.request_stop();
    auto cancelled = run_worker_processes(*plan, stopped.get_token());
    require(cancelled && cancelled->size() == 2 && !(*cancelled)[0].capture &&
                !(*cancelled)[1].capture, "Pre-cancelled group must not launch");
}

void test_rejections(const std::string& executable) {
    using namespace cx::api;
    WorkerProgram program{executable, {}, {}};
    auto request = make_request();
    WorkerPlanOptions options;
    options.process_count = 2;
    request.options.endpoint = cx::net::Endpoint::from_ipv4(
        {std::byte{127}, std::byte{0}, std::byte{0}, std::byte{1}}, 8080);
    auto plan = make_worker_plan(request, program, options);
    require(plan.has_value(), "Expected plan with independent binds");
    require(!make_worker_commands(*plan), "Duplicate port must be rejected");
    require(!run_worker_processes(*plan), "Invalid group must not launch");

    options.process_count = 1;
    program.environment = {{worker_index_environment, "99"}};
    plan = make_worker_plan(request, program, options);
    require(plan && !make_worker_commands(*plan), "Reserved environment must be rejected");
    program.environment.clear();
    program.executable = "relative-worker";
    plan = make_worker_plan(request, program, options);
    // Plans may validate paths earlier than the command builder.
    require(!plan || !make_worker_commands(*plan), "Relative executable must be rejected");
}

void test_spawn_failure(const std::string& executable) {
    using namespace cx::api;
    WorkerProgram program{executable + ".missing-worker-executable", {}, {}};
    WorkerPlanOptions options;
    options.process_count = 2;
    auto plan = make_worker_plan(make_request(), program, options);
    require(plan.has_value(), "Expected plan for missing executable");
    auto results = run_worker_processes(*plan);
    require(results && results->size() == 2, "Expected launch results");
    bool saw_error = false;
    for (const auto& result : *results) {
        if (result.capture && !*result.capture) {
            saw_error = true;
            require(result.capture->error().stage() != cx::app::CaptureStage::validate,
                    "Missing executable should reach native launch");
        }
    }
    require(saw_error, "Expected native launch error");
}

} // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string_view(argv[1]) == "--helper") return helper_main(argc, argv);
    require(argc > 0 && argv[0] && *argv[0], "Missing executable path");
    const auto executable = executable_path(argv[0]);
    test_children(executable);
    test_rejections(executable);
    test_spawn_failure(executable);
    return EXIT_SUCCESS;
}
