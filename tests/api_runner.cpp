// SPDX-License-Identifier: Apache-2.0
#include <cx/api/runner.hpp>

#include <cassert>
#include <csignal>
#include <string_view>
#include <vector>

using namespace std::string_view_literals;

int main() {
    {
        const std::vector args{"--host"sv, "::1"sv, "--port"sv, "0"sv,
            "--max-connections"sv, "20"sv, "--workers"sv, "4"sv,
            "--io-timeout"sv, "2500"sv, "--keep-alive-requests"sv, "8"sv,
            "--max-request-bytes"sv,"32"sv,"--max-response-bytes"sv,"8192"sv,
            "--max-head-bytes"sv,"2048"sv,"--max-header-fields"sv,"16"sv,
            "--listen-backlog"sv,"4"sv};
        auto parsed = cx::api::parse_runner_arguments(args);
        assert(parsed);
        assert(parsed->options.endpoint.family() == cx::net::AddressFamily::ipv6);
        assert(parsed->options.endpoint.port() == 0);
        assert(parsed->options.max_connections == 20);
        assert(parsed->options.workers == 4);
        assert(parsed->options.max_requests_per_connection == 8);
        assert(parsed->options.max_request_bytes==32 && parsed->options.max_response_bytes==8192);
        assert(parsed->options.max_head_bytes==2048 && parsed->options.max_header_fields==16);
        assert(parsed->options.listen_backlog==4);
        assert(parsed->options.io_timeout == std::chrono::milliseconds(2500));
    }
    {
        assert(!cx::api::parse_runner_arguments({"--listen-backlog","2147483648"}));
        assert(!cx::api::parse_runner_arguments({"--max-request-bytes","0"}));
        cx::api::App app;
        cx::api::RunnerRequest request;
        request.options.max_head_bytes=0;
        auto rejected=cx::api::run(app,request);
        assert(!rejected && rejected.error().code==cx::api::RunnerErrorCode::invalid_argument);
    }
    {
        auto endpoint = cx::api::runner_endpoint("127.0.0.1", "9001");
        assert(endpoint);
        assert(endpoint->family() == cx::net::AddressFamily::ipv4);
        assert(endpoint->port() == 9001);
        assert(!cx::api::runner_endpoint("localhost", "80"));
        assert(!cx::api::runner_endpoint("127.0.0.1", "65536"));
    }
    {
        const std::vector args{"--openapi"sv};
        auto parsed = cx::api::parse_runner_arguments(args);
        assert(parsed && parsed->emit_openapi);
        cx::api::App app;
        auto result = cx::api::run_interruptible(app, *parsed);
        assert(result);
        assert(!result->empty());
        assert(result->find("openapi") != std::string::npos);
    }
    {
        cx::api::App app;
        cx::api::RunnerRequest request;
        request.options.endpoint = *cx::api::runner_endpoint("127.0.0.1","0");
        bool started=false, stopped=false;
        cx::api::RunnerCallbacks callbacks;
        callbacks.startup=[&](const cx::net::Endpoint&) { started=true; std::raise(SIGINT); };
        callbacks.shutdown=[&](const cx::api::ServerReport& report) { stopped=report.stopped; };
        auto result=cx::api::run_interruptible(app,request,std::move(callbacks));
        assert(result && started && stopped);
    }
}
