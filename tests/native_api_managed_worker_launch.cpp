// SPDX-License-Identifier: Apache-2.0
#include "native_api_worker_launch.hpp"
#include <cx/api/controlled_worker_runner.hpp>
#include <cx/api/worker_process.hpp>
#include <cx/http/exchange.hpp>
#include <cx/http/url.hpp>
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {
std::string utf8(const std::filesystem::path& path) {
    const auto text = path.u8string();
    return {reinterpret_cast<const char*>(text.data()), text.size()};
}
int child(int argc, char** argv) {
    const char* directory = std::getenv("CX_API_EXPECTED_DIRECTORY");
    if (!directory || !std::filesystem::equivalent(std::filesystem::current_path(), std::filesystem::u8path(directory))) return 90;
    std::vector<std::string_view> arguments;
    for (int i = 2; i < argc; ++i) arguments.emplace_back(argv[i]);
    auto request = cx::api::parse_runner_arguments(arguments);
    if (!request) return 91;
    cx::api::App app;
    cx::api::RouteSpec route;
    route.method = "GET";
    route.path = "/ready";
    route.operation_id = "managed-ready";
    const char* raw_index = std::getenv(cx::api::worker_index_environment);
    const std::string index = raw_index ? raw_index : "foreground";
    if (!app.add(route, [index](const cx::api::RequestContext&) {
        cx::http::Response response;
        response.body = {std::byte{'o'}, std::byte{'k'}};
        (void)response.headers.append("X-Worker-Index", index);
        return response;
    })) return 92;
    auto ran = cx::api::run_managed(app, *request);
    if (!ran) return 93;
    std::cout << "managed worker completed" << std::endl;
    return 0;
}
}
int main(int argc, char** argv) {
    using namespace cx::api;
    using namespace std::chrono;
    if (argc > 1 && std::string_view(argv[1]) == "--managed-child") return child(argc, argv);
    const auto directory = std::filesystem::current_path() / "managed-worker-fixture";
    std::filesystem::create_directories(directory);
    WorkerProgram program;
    program.executable = utf8(std::filesystem::absolute(std::filesystem::path(argv[0])));
    program.arguments = {"--managed-child"};
    program.working_directory = utf8(directory);
    program.environment = {{"CX_API_EXPECTED_DIRECTORY", program.working_directory}};
#ifdef _WIN32
    if (const char* root = std::getenv("SystemRoot")) program.environment.push_back({"SystemRoot", root});
    if (const char* search = std::getenv("PATH")) program.environment.push_back({"PATH", search});
#endif
    RunnerRequest request;
    request.options.endpoint = *runner_endpoint("127.0.0.1", "0");
    request.options.workers = 1;
    request.options.max_connections = 1;
    WorkerPlanOptions options;
    options.process_count = 2;
    options.shutdown_budget = seconds{8};
    const auto plan = make_worker_plan(request, program, options);
    assert(plan);
    unsigned ready = 0;
    const auto result = launch_native_worker_group(*plan, "cx_managed_launch_test", seconds{20}, milliseconds{0},
        [&](std::size_t, std::string_view endpoint) {
            const auto url_text = "http://" + std::string(endpoint) + "/ready";
            auto text = cx::TextView::check(url_text);
            assert(text);
            auto url = cx::http::Url::parse(*text);
            assert(url);
            cx::http::Request request;
            request.method = "GET";
            auto received = cx::http::request(*url, std::move(request));
            assert(received && received->status == 200);
            ++ready;
        });
    if (!result) std::cerr << result.error() << '\n';
    else if (result->status != 0 || ready != 2) std::cerr << result->report.dump(2) << '\n' << result->err << result->out;
    assert(result && result->status == 0 && ready == 2);
    assert(result->report.at("endpoints").size() == 2);
    assert(result->report.at("forced") == false);
    assert(result->out.find("managed worker completed") != std::string::npos);

    unsigned forwarded = 0;
    const auto proxy = launch_native_worker_group(*plan, "cx_managed_proxy_test", seconds{20}, milliseconds{0}, {},
        *runner_endpoint("127.0.0.1", "0"), [&](std::string_view front) {
            const auto url_text = "http://" + std::string(front) + "/ready";
            auto text = cx::TextView::check(url_text);
            assert(text);
            auto url = cx::http::Url::parse(*text);
            assert(url);
            for (unsigned i=0; i<2; ++i) {
                cx::http::Request call;
                cx::http::ClientOptions client;
                client.read_timeout = client.write_timeout = seconds{8};
                const auto response = cx::http::request(*url, std::move(call), client);
                assert(response && response->status == 200);
                assert(response->headers.first("X-Worker-Index") == std::to_string(i));
                ++forwarded;
            }
        });
    if (!proxy) std::cerr << proxy.error() << '\n';
    else if (proxy->status != 0 || forwarded != 2) std::cerr << proxy->report.dump(2) << proxy->err;
    assert(proxy && proxy->status == 0 && forwarded == 2);
    assert(proxy->report.at("proxy").at("succeeded") == 2);
}
