// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/http/problem.hpp>
#include <cx/json.hpp>

#include <exception>
#include <vector>

namespace cx::api {

// An explicitly declared HTTP error. All response data is owned by the error.
// Only caller-supplied Problem fields are exposed to the client.
class HttpError : public std::exception {
public:
    explicit HttpError(cx::http::Problem problem,
                       std::vector<cx::http::Header> headers = {});

    [[nodiscard]] const cx::http::Problem& problem() const& noexcept { return problem_; }
    [[nodiscard]] const std::vector<cx::http::Header>& headers() const& noexcept { return headers_; }
    const cx::http::Problem& problem() const&& = delete;
    const std::vector<cx::http::Header>& headers() const&& = delete;

    [[nodiscard]] const char* what() const noexcept override;

    // Invalid problems or headers produce a generic internal server error.
    [[nodiscard]] cx::http::Response response() const;

private:
    cx::http::Problem problem_;
    std::vector<cx::http::Header> headers_;
};

// Convert an explicitly declared HTTP error to a response.
[[nodiscard]] cx::http::Response http_error_response(const HttpError& error);

// JSON Schema describing the actual Problem Details response.
[[nodiscard]] cx::json::value http_problem_schema();

// Construct a private, generic server error response.
[[nodiscard]] cx::http::Response internal_error_response();

} // namespace cx::api
