// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/app.hpp>
#include <cx/api/openapi.hpp>
#include <cx/api/server.hpp>
#include <cx/net/endpoint.hpp>

#include <chrono>
#include <cstddef>
#include <functional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace cx::api {

struct RunnerOptions {
    net::Endpoint endpoint = net::Endpoint::from_ipv4(
        {std::byte{127}, std::byte{0}, std::byte{0}, std::byte{1}}, 8080);
    std::size_t max_connections = 1024;
    std::size_t workers = 16;
    std::chrono::milliseconds io_timeout{5000};
    std::size_t max_requests_per_connection = 1;
    std::size_t max_request_bytes = 16u*1024u*1024u;
    std::size_t max_response_bytes = 16u*1024u*1024u;
    std::size_t max_head_bytes = 64u*1024u;
    std::size_t max_header_fields = 128;
    int listen_backlog = 128;
    http::ServerProtocol protocol = http::ServerProtocol::http1;
};

struct RunnerCallbacks {
    std::function<void(const net::Endpoint&)> startup;
    std::function<void(const ServerReport&)> shutdown;
};

struct RunnerRequest {
    RunnerOptions options;
    bool emit_openapi = false;
    bool emit_openapi_client = false;
};

enum class RunnerErrorCode { invalid_argument, endpoint, listen, serve, callback, signal_handler, lifespan, worker_control };
struct RunnerError {
    RunnerErrorCode code;
    std::string detail;
    net::NetError network{};
    ServerError server{};
};

// Parses explicit command-line style arguments. The program name is not included.
// Supported: --host numeric IPv4/IPv6, --port 0..65535, --max-connections N,
// --workers N, --io-timeout milliseconds, --keep-alive-requests N,
// --max-request-bytes N, --max-response-bytes N, --max-head-bytes N,
// --max-header-fields N, --listen-backlog N, --protocol http1|h2c, and --openapi.
std::expected<RunnerRequest, RunnerError>
parse_runner_arguments(const std::vector<std::string_view>& arguments);

// Constructs an explicit numeric endpoint without performing DNS resolution.
std::expected<net::Endpoint, RunnerError>
runner_endpoint(std::string_view host, std::string_view port);

// Runs the borrowed App until stop is requested or the server reports an error.
// When --openapi was selected, returns the serialized document and never listens.
// The application must outlive this call and all active request handlers.
// App lifespan is entered after binding and released after all workers drain.
std::expected<std::string, RunnerError>
run(App& app, const RunnerRequest& request, std::stop_token stop = {},
    RunnerCallbacks callbacks = {}, OpenApiInfo info = {"cx-api", "1.0.0", {}});

// CLI-oriented service entry. An explicit call installs process interrupt handlers
// for its duration and translates SIGINT/SIGTERM into the normal stop token.
// Only one interruptible runner may be active in a process.
std::expected<std::string, RunnerError>
run_interruptible(App& app, const RunnerRequest& request,
                  RunnerCallbacks callbacks = {}, OpenApiInfo info = {"cx-api", "1.0.0", {}});

} // namespace cx::api
