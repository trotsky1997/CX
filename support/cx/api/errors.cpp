// SPDX-License-Identifier: Apache-2.0
#include <cx/api/errors.hpp>

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace cx::api {
namespace {

cx::http::Response emergency_response() {
    cx::http::Response response;
    response.status = 500;
    response.reason = "Internal Server Error";
    response.version = "HTTP/1.1";
    constexpr std::string_view body = R"({"title":"Internal Server Error","status":500})";
    (void)response.headers.set("Content-Type", "application/problem+json");
    (void)response.headers.set("Content-Length", std::to_string(body.size()));
    for (char ch : body) response.body.push_back(static_cast<std::byte>(ch));
    return response;
}

} // namespace

HttpError::HttpError(cx::http::Problem problem, std::vector<cx::http::Header> headers)
    : problem_(std::move(problem)), headers_(std::move(headers)) {}

const char* HttpError::what() const noexcept {
    return "HTTP error";
}

cx::http::Response HttpError::response() const {
    return http_error_response(*this);
}

cx::http::Response internal_error_response() {
    cx::http::Problem problem;
    problem.status = 500;
    problem.title = "Internal Server Error";
    cx::http::ProblemResponseOptions options;
    options.serialize.require_error_status = true;
    auto response = cx::http::build_problem_response(problem, options);
    if (response) return std::move(*response);
    return emergency_response();
}

cx::http::Response http_error_response(const HttpError& error) {
    const auto& problem = error.problem();
    if (problem.status < 400 || problem.status > 599) return internal_error_response();

    cx::http::ProblemResponseOptions options;
    options.serialize.require_error_status = true;
    options.extra_headers = error.headers();
    auto response = cx::http::build_problem_response(problem, options);
    if (!response) return internal_error_response();
    return std::move(*response);
}

cx::json::value http_problem_schema() {
    using cx::json::array;
    using cx::json::object;
    object error_fields{{"path",object{{"type","string"}}},{"code",object{{"type","string"}}},
                        {"message",object{{"type","string"}}}};
    object issue{{"type","object"},{"required",array{"path","code","message"}},
                 {"properties",std::move(error_fields)}};
    object properties{{"status",object{{"type","integer"}}},{"title",object{{"type","string"}}},
        {"type",object{{"type","string"}}},{"detail",object{{"type","string"}}},
        {"instance",object{{"type","string"}}},
        {"errors",object{{"type","array"},{"items",std::move(issue)}}}};
    return object{{"type","object"},{"required",array{"status","title"}},{"properties",std::move(properties)}};
}

} // namespace cx::api
