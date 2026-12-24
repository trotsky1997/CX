// SPDX-License-Identifier: Apache-2.0
#include <cx/api.hpp>
#include <iostream>
#include <string_view>
#include <utility>
#include <vector>

// This is a separate application entry point. It uses the regular runner and
// owns its explicit deployment origins; it never trusts Host/proxy fields to
// determine them.
int main(int argc, char** argv) {
    cx::api::App app;
    cx::api::CorsOptions options;
    options.resource_origin = "http://127.0.0.1:8080";
    options.allowed_origins = {"http://127.0.0.1:3000"};
    options.allowed_methods = {"GET", "POST"};
    options.allowed_headers = {"Content-Type", "Authorization"};
    options.expose_headers = {"X-Request-Id"};
    options.allow_credentials = true;
    options.max_age_seconds = 300;
    options.rejected_requests = cx::api::CorsRejection::forbidden;
    auto middleware = cx::api::cors(std::move(options));
    if (!middleware || !app.use(std::move(*middleware))) return 2;

    cx::api::RouteSpec value;
    value.path = "/value";
    value.operation_id = "value";
    if (!app.add(std::move(value), [](const cx::api::RequestContext&) {
        cx::http::Response response;
        if (!response.headers.set("X-Request-Id", "local-example")) {
            response.status = 500;
            response.reason = "Internal Server Error";
        }
        return response;
    })) return 2;
    std::vector<std::string_view> arguments;
    for (int i = 1; i < argc; ++i) arguments.emplace_back(argv[i]);
    auto request = cx::api::parse_runner_arguments(arguments);
    if (!request) {
        std::cerr << request.error().detail << '\n';
        return 2;
    }
    auto result = cx::api::run_interruptible(app, *request);
    if (!result) {
        std::cerr << result.error().detail << '\n';
        return 1;
    }
    if (request->emit_openapi) std::cout << *result << '\n';
    return 0;
}
