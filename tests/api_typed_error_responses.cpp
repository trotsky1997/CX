// SPDX-License-Identifier: Apache-2.0

#include <cx/api/typed_error_responses.hpp>
#include <cx/api/app.hpp>
#include <cx/api/errors.hpp>
#include <cx/http/problem.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <expected>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

enum class BillingError {
    invalid_coupon,
    account_frozen,
    rate_limited,
    invalid_mapping,
};

enum class RuntimeErrorCode {
    conflict,
    not_found,
    unmapped,
};

struct RateLimitExtension {
    unsigned retry_after_seconds = 0;
    std::string scope;
};

[[nodiscard]] bool iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto ca = static_cast<unsigned char>(a[i]);
        const auto cb = static_cast<unsigned char>(b[i]);
        if (std::tolower(ca) != std::tolower(cb)) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] std::optional<std::string_view> find_header(
    const cx::http::Headers& headers,
    std::string_view name) noexcept {
    return headers.first(name);
}

[[nodiscard]] bool contains(std::string_view haystack, std::string_view needle) noexcept {
    return haystack.find(needle) != std::string_view::npos;
}

std::string body_text(const std::vector<std::byte>& bytes) {
    std::string result;
    for (const auto byte : bytes) result.push_back(static_cast<char>(byte));
    return result;
}
bool contains(const std::vector<std::byte>& bytes, std::string_view needle) {
    return contains(body_text(bytes), needle);
}
std::vector<std::byte> bytes(std::string_view value) {
    std::vector<std::byte> result;
    for (const auto c : value) result.push_back(static_cast<std::byte>(c));
    return result;
}

void require(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "Test failure: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

} // namespace

template<>
struct cx::api::ErrorProblemTraits<BillingError> {
    static constexpr ErrorProblemSpec describe(BillingError code) noexcept {
        switch (code) {
        case BillingError::invalid_coupon:
            return {
                400,
                "Invalid Coupon",
                "The provided coupon code cannot be applied.",
                "https://example.test/problems/invalid-coupon",
            };
        case BillingError::account_frozen:
            return {
                403,
                "Account Frozen",
                "Billing operations are disabled for this account.",
                "https://example.test/problems/account-frozen",
            };
        case BillingError::rate_limited:
            return {
                429,
                "Too Many Requests",
                "Billing request rate limit exceeded.",
                "https://example.test/problems/rate-limited",
            };
        case BillingError::invalid_mapping:
            // Non-error status must be rejected and converted to a generic 500 internal error.
            return {200, "Not An Error", "", "about:blank"};
        }
        return {};
    }
};

template<>
struct cx::api::ProblemExtensionTraits<RateLimitExtension> {
    static void apply(const RateLimitExtension& ext, cx::http::Problem& problem) {
        if (!ext.scope.empty()) {
            problem.errors.push_back(cx::http::ProblemFieldError{
                "scope",
                "rate_limited",
                "Rate limit exceeded for scope: " + ext.scope,
            });
        }
        if (ext.retry_after_seconds > 0) {
            problem.errors.push_back(cx::http::ProblemFieldError{
                "retry_after_seconds",
                "retry_after",
                std::to_string(ext.retry_after_seconds),
            });
        }
    }
};

namespace {

void test_direct_handler_and_override_detail() {
    cx::api::App app;
    cx::api::RouteSpec spec;
    spec.method = "POST";
    spec.path = "/billing/coupons";
    spec.operation_id = "apply_coupon";

    auto added = app.add(spec, [](const cx::api::RequestContext& ctx) -> cx::http::Response {
        if (ctx.query_param("mode") == std::optional<std::string_view>{"bad"}) {
            return cx::api::problem_response(
                BillingError::invalid_coupon,
                "Coupon EXPIRED2026 has expired.",
                "/billing/coupons/EXPIRED2026");
        }
        if (ctx.query_param("mode") == std::optional<std::string_view>{"broken"}) {
            return cx::api::problem_response(BillingError::invalid_mapping);
        }
        cx::http::Response ok;
        ok.status = 200;
        ok.body = bytes("{\"applied\":true}");
        return ok;
    });
    require(added.has_value(), "direct route registration should succeed");

    {
        cx::http::Request req;
        req.method = "POST";
        req.target = "/billing/coupons?mode=bad";
        const auto res = app.dispatch(req);
        require(res.status == 400, "mapped invalid_coupon status should be 400");
        const auto ct = find_header(res.headers, "Content-Type");
        require(ct.has_value() && contains(*ct, cx::http::kProblemMediaType),
                "Content-Type should be application/problem+json");
        require(contains(res.body, "\"title\":\"Invalid Coupon\""), "body should contain mapped title");
        require(contains(res.body, "\"detail\":\"Coupon EXPIRED2026 has expired.\""),
                "body should contain overridden detail");
        require(contains(res.body, "\"instance\":\"/billing/coupons/EXPIRED2026\""),
                "body should contain instance");
    }

    {
        cx::http::Request req;
        req.method = "POST";
        req.target = "/billing/coupons?mode=broken";
        const auto res = app.dispatch(req);
        require(res.status == 500, "invalid enum mapping should fail safe to 500");
        require(!contains(res.body, "Not An Error"), "invalid mapping title must not leak");
    }
}

void test_typed_extension_and_expected_handler_wrapper() {
    cx::api::App app;
    cx::api::RouteSpec spec;
    spec.method = "GET";
    spec.path = "/billing/quota";
    spec.operation_id = "check_quota";

    auto added = cx::api::add_problem_route(
        app,
        spec,
        {BillingError::rate_limited, BillingError::account_frozen},
        [](const cx::api::RequestContext& ctx)
            -> std::expected<cx::http::Response, cx::api::TypedProblem<BillingError, std::optional<RateLimitExtension>>> {
            const auto state = ctx.query_param("state");
            if (state == std::optional<std::string_view>{"limited"}) {
                auto err = cx::api::make_typed_problem(
                    BillingError::rate_limited,
                    std::optional<RateLimitExtension>{RateLimitExtension{30, "invoices"}});
                err.headers.push_back(cx::http::Header{"Retry-After", "30"});
                return std::unexpected(std::move(err));
            }
            if (state == std::optional<std::string_view>{"frozen"}) {
                return std::unexpected(cx::api::TypedProblem<BillingError, std::optional<RateLimitExtension>>{
                    .code = BillingError::account_frozen,
                });
            }
            if (state == std::optional<std::string_view>{"throw_http"}) {
                cx::http::Problem p;
                p.status = 409;
                p.title = "Conflict";
                p.detail = "Explicit HttpError";
                throw cx::api::HttpError(std::move(p));
            }
            if (state == std::optional<std::string_view>{"throw_unknown"}) {
                throw std::runtime_error("secret database connection string");
            }
            cx::http::Response ok;
            ok.status = 200;
            ok.body = bytes("{\"status\":\"ok\"}");
            return ok;
        });
    require(added.has_value(), "add_problem_route should succeed");
    require(!app.routes().empty(), "route metadata should be recorded");
    const auto& recorded_responses = app.routes().front().responses;
    require(std::any_of(recorded_responses.begin(), recorded_responses.end(), [](const auto& r) {
                return r.status == 429 && r.body.has_value() && r.body->media_type == cx::http::kProblemMediaType;
            }),
            "429 ProblemDetails response schema should be registered on RouteSpec");
    require(std::any_of(recorded_responses.begin(), recorded_responses.end(), [](const auto& r) {
                return r.status == 403 && r.body.has_value() && r.body->media_type == cx::http::kProblemMediaType;
            }),
            "403 ProblemDetails response schema should be registered on RouteSpec");

    {
        cx::http::Request req;
        req.method = "GET";
        req.target = "/billing/quota?state=ok";
        const auto res = app.dispatch(req);
        require(res.status == 200, "success path should return 200");
        require(body_text(res.body) == "{\"status\":\"ok\"}", "success body should be preserved");
    }

    {
        cx::http::Request req;
        req.method = "GET";
        req.target = "/billing/quota?state=limited";
        const auto res = app.dispatch(req);
        require(res.status == 429, "rate_limited should return 429");
        const auto retry_after = find_header(res.headers, "Retry-After");
        require(retry_after == std::optional<std::string_view>{"30"},
                "custom problem header should be forwarded");
        require(contains(res.body, "\"title\":\"Too Many Requests\""), "body should contain title");
        require(contains(res.body, "Rate limit exceeded for scope: invoices"),
                "typed model extension should populate problem errors");
        require(contains(res.body, "\"retry_after_seconds\""),
                "typed model extension should emit retry_after_seconds field error");
    }

    {
        cx::http::Request req;
        req.method = "GET";
        req.target = "/billing/quota?state=frozen";
        const auto res = app.dispatch(req);
        require(res.status == 403, "account_frozen without optional extension should return 403");
        require(contains(res.body, "\"detail\":\"Billing operations are disabled for this account.\""),
                "default detail should be used when not overridden");
    }

    {
        cx::http::Request req;
        req.method = "GET";
        req.target = "/billing/quota?state=throw_http";
        const auto res = app.dispatch(req);
        require(res.status == 409, "thrown HttpError should be converted via http_error_response");
        require(contains(res.body, "\"detail\":\"Explicit HttpError\""),
                "explicit HttpError detail should be returned");
    }

    {
        cx::http::Request req;
        req.method = "GET";
        req.target = "/billing/quota?state=throw_unknown";
        const auto res = app.dispatch(req);
        require(res.status == 500, "unknown exception must return 500");
        require(!contains(res.body, "secret database connection string"),
                "unknown exception message must never leak");
    }
}

void test_runtime_error_problem_map() {
    cx::api::ErrorProblemMap<RuntimeErrorCode> error_map{
        {RuntimeErrorCode::conflict, {409, "Resource Conflict", "Resource state changed."}},
        {RuntimeErrorCode::not_found, {404, "Resource Not Found", "Target resource was not found."}},
    };

    cx::api::App app;
    cx::api::RouteSpec spec;
    spec.method = "DELETE";
    spec.path = "/items/{id}";
    spec.operation_id = "delete_item";
    spec.parameters.push_back({"id", cx::api::ParameterLocation::path, true,
        cx::json::object{{"type", "string"}}, "Local item identifier"});

    auto added = cx::api::add_problem_route(
        app,
        spec,
        std::move(error_map),
        [](const cx::api::RequestContext& ctx) -> std::expected<cx::http::Response, RuntimeErrorCode> {
            const auto id = ctx.path_param("id");
            if (id == std::optional<std::string_view>{"missing"}) {
                return std::unexpected(RuntimeErrorCode::not_found);
            }
            if (id == std::optional<std::string_view>{"locked"}) {
                return std::unexpected(RuntimeErrorCode::conflict);
            }
            if (id == std::optional<std::string_view>{"unmapped"}) {
                return std::unexpected(RuntimeErrorCode::unmapped);
            }
            cx::http::Response ok;
            ok.status = 204;
            return ok;
        });
    require(added.has_value(), "map-based route registration should succeed");

    {
        cx::http::Request req;
        req.method = "DELETE";
        req.target = "/items/missing";
        const auto res = app.dispatch(req);
        require(res.status == 404, "mapped not_found should return 404");
        require(contains(res.body, "\"title\":\"Resource Not Found\""), "body should include 404 title");
    }

    {
        cx::http::Request req;
        req.method = "DELETE";
        req.target = "/items/unmapped";
        const auto res = app.dispatch(req);
        require(res.status == 500, "unmapped enum value must fail safe to 500");
    }
}

} // namespace

int main() {
    test_direct_handler_and_override_detail();
    test_typed_extension_and_expected_handler_wrapper();
    test_runtime_error_problem_map();
    return 0;
}
