// SPDX-License-Identifier: Apache-2.0
#include <cx/api/access_policy.hpp>
#include <cx/http/problem.hpp>

#include <cstddef>
#include <string>
#include <utility>

namespace cx::api {
namespace {

cx::http::Response internal_error() {
    cx::http::Problem problem;
    problem.status = 500;
    problem.title = "Internal Server Error";
    auto response = cx::http::build_problem_response(problem);
    if (response) return std::move(*response);

    // The fixed problem above should serialize with default options. Keep a
    // generic response available if the problem builder reports an error.
    cx::http::Response fallback;
    fallback.status = 500;
    fallback.reason = "Internal Server Error";
    constexpr char body[] = "{\"type\":\"about:blank\",\"title\":\"Internal Server Error\",\"status\":500}";
    for (std::size_t i = 0; i < sizeof(body) - 1; ++i) {
        fallback.body.push_back(static_cast<std::byte>(body[i]));
    }
    (void)fallback.headers.set("Content-Type", cx::http::kProblemMediaType);
    (void)fallback.headers.set("Content-Length", std::to_string(sizeof(body) - 1));
    return fallback;
}

cx::http::Response rejected(unsigned status, const std::optional<std::string>& challenge) {
    cx::http::Problem problem;
    problem.status = status;
    problem.title = status == 401 ? "Unauthorized" : "Forbidden";
    cx::http::ProblemResponseOptions options;
    if (status == 401 && challenge) {
        options.extra_headers.push_back({"WWW-Authenticate", *challenge});
    }
    auto response = cx::http::build_problem_response(problem, options);
    if (!response) return internal_error();
    return std::move(*response);
}

} // namespace

Handler authorize(Handler next, AccessPolicy policy, std::optional<std::string> challenge) {
    return [next = std::move(next), policy = std::move(policy),
            challenge = std::move(challenge)](const RequestContext& context) -> cx::http::Response {
        try {
            if (!next || !policy) return internal_error();
            switch (policy(context)) {
            case AccessDecision::allow:
                return next(context);
            case AccessDecision::authentication_required:
                return rejected(401, challenge);
            case AccessDecision::forbidden:
                return rejected(403, std::nullopt);
            }
        } catch (...) {
            // Never expose exception text or request data.
        }
        return internal_error();
    };
}

} // namespace cx::api
