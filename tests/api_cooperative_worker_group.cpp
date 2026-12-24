// SPDX-License-Identifier: Apache-2.0
#include <cx/api/cooperative_worker_group.hpp>
#include <cx/api/controlled_worker_runner.hpp>
#include <cx/http/exchange.hpp>
#include <cx/http/url.hpp>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stop_token>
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

std::string executable_path(const char* argv0) {
    std::error_code error;
    auto path = std::filesystem::absolute(std::filesystem::path(argv0), error);
    require(!error, "Cannot resolve test executable");
    const auto utf8 = path.u8string();
    return std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size());
}

int child_main(int argc, char** argv) {
    std::vector<std::string_view> args;
    for (int i = 2; i < argc; ++i) args.emplace_back(argv[i]);
    auto request = cx::api::parse_runner_arguments(args);
    if (!request) return 80;
    cx::api::App app;
    cx::api::RouteSpec route;
    route.path = "/ready";
    route.operation_id = "ready";
    if (!app.add(std::move(route), [](const cx::api::RequestContext&) {
        cx::http::Response response;
        response.body = {std::byte{'o'}, std::byte{'k'}};
        (void)response.headers.set("Content-Type", "text/plain");
        return response;
    })) return 83;
    std::atomic<bool> started{false};
    std::atomic<bool> stopped{false};
    cx::api::RunnerCallbacks callbacks;
    callbacks.startup = [&](const cx::net::Endpoint&) { started.store(true); };
    callbacks.shutdown = [&](const cx::api::ServerReport&) { stopped.store(true); };
    auto result = cx::api::run_managed(
        app, *request, std::move(callbacks), {"cooperative-test", "1.0.0", {}});
    if (!result) return 81;
    if (!started.load() || !stopped.load()) return 82;
    return 0;
}

cx::api::RunnerRequest make_request() {
    cx::api::RunnerRequest request;
    request.options.endpoint = cx::net::Endpoint::from_ipv4(
        {std::byte{127}, std::byte{0}, std::byte{0}, std::byte{1}}, 0);
    request.options.workers = 2;
    return request;
}

cx::api::WorkerProgram make_program(const std::string& executable) {
    cx::api::WorkerProgram program{executable, {"--controlled-child"}, {}};
#ifdef _WIN32
    // A complete environment is supplied to each child. Windows components
    // may require SystemRoot during process and socket initialization.
    if (const char* root = std::getenv("SystemRoot"))
        program.environment.push_back({"SystemRoot", root});
#endif
    return program;
}

void test_cooperative_shutdown(const std::string& executable) {
    using namespace cx::api;
    using namespace std::chrono;
    WorkerPlanOptions options;
    options.process_count = 2;
    options.shutdown_budget = seconds{10};
    auto plan = make_worker_plan(make_request(), make_program(executable), options);
    require(plan.has_value(), "Expected valid worker plan");

    std::stop_source stop;
    std::vector<std::size_t> callbacks;
    std::vector<cx::net::Endpoint> endpoints;
    auto report = run_cooperative_worker_group(
        *plan, "cx_cooperative_test", seconds{20}, stop.get_token(),
        [&](std::size_t index) {
            callbacks.push_back(index);
            if (callbacks.size() == options.process_count) stop.request_stop();
        }, [&](std::size_t index, const cx::net::Endpoint& endpoint) {
            require(index == endpoints.size() && endpoint.port() != 0, "Actual worker endpoint is required");
            endpoints.push_back(endpoint);
            const auto address = "http://127.0.0.1:" + std::to_string(endpoint.port()) + "/ready";
            const auto text = cx::TextView::check(address);
            require(bool(text), "Endpoint URL text");
            auto url = cx::http::Url::parse(*text);
            require(bool(url), "Endpoint URL parse");
            cx::http::Request request;
            request.method = "GET";
            auto response = cx::http::request(*url, std::move(request));
            require(bool(response) && response->status == 200 &&
                response->body == std::vector<std::byte>{std::byte{'o'}, std::byte{'k'}},
                "Worker must serve its own announced endpoint");
        });
    require(report.has_value(), "Expected a group report");
    require(!report->control_error, "Unexpected control error");
    require(report->stop_requested && !report->startup_timed_out && !report->forced,
            "Expected graceful shutdown after readiness");
    require(report->ready_indices == std::vector<std::size_t>{0, 1}, "Expected both ready indices");
    require(callbacks == report->ready_indices, "Expected readiness callbacks");
    require(endpoints.size() == 2 && report->ready_endpoints.size() == 2, "Expected two published endpoints");
    require(endpoints[0].port() != endpoints[1].port(), "Workers must own distinct bound ports");
    require(report->ready_endpoints[0].endpoint == endpoints[0], "Report preserves actual endpoint");
    require(report->captures && report->captures->size() == 2, "Expected two capture results");
    for (std::size_t i = 0; i < report->captures->size(); ++i) {
        const auto& child = (*report->captures)[i];
        require(child.index == i && child.capture && child.capture->has_value(),
                "Expected a launched child capture");
        const auto& capture = **child.capture;
        require(capture.status.exited() && capture.status.value == 0,
                "Expected successful child startup and shutdown callbacks");
        require(!capture.cancelled, "Graceful child must not be forcibly cancelled");
    }
}

void test_reserved_environment(const std::string& executable) {
    using namespace cx::api;
    auto program = make_program(executable);
    program.environment.push_back({worker_control_prefix_environment, "collision"});
    auto plan = make_worker_plan(make_request(), program);
    require(plan.has_value(), "Expected plan with control environment entry");
    auto report = run_cooperative_worker_group(*plan, "cx_cooperative_collision", std::chrono::seconds{1});
    require(!report, "Reserved control prefix must be rejected");
#ifdef _WIN32
    program.environment.back().name = "cx_api_worker_control_prefix";
    plan = make_worker_plan(make_request(), program);
    require(plan.has_value(), "Expected plan with lowercase control entry");
    require(!run_cooperative_worker_group(*plan, "cx_cooperative_collision", std::chrono::seconds{1}),
            "Windows control prefix collision must be rejected case insensitively");
#endif
}

void test_invalid_timeout(const std::string& executable) {
    auto plan = cx::api::make_worker_plan(make_request(), make_program(executable));
    require(plan.has_value(), "Expected valid worker plan");
    require(!cx::api::run_cooperative_worker_group(*plan, "cx_cooperative_timeout", std::chrono::milliseconds{-1}),
            "Negative startup timeout must be rejected");
    require(!cx::api::run_cooperative_worker_group(*plan, "invalid prefix", std::chrono::seconds{1}),
            "Invalid event prefix must be rejected");
}

} // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string_view(argv[1]) == "--controlled-child")
        return child_main(argc, argv);
    const auto executable = executable_path(argv[0]);
    test_reserved_environment(executable);
    test_invalid_timeout(executable);
    test_cooperative_shutdown(executable);
    return EXIT_SUCCESS;
}
