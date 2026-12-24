// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/http/middleware.hpp>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cx::api {

// The application supplies the resolver and owns the meaning and lifecycle of
// its principals. This helper never acquires or interprets tokens.
struct BearerPrincipal {
    std::string subject;
    std::vector<std::string> scopes;
};

struct BearerFailure {
    enum class Code {
        missing_credentials,
        malformed_authorization,
        invalid_token,
        insufficient_scope,
        resolver_failure
    } code;
    std::string detail;
};

using BearerResolver =
    std::function<std::optional<BearerPrincipal>(std::string_view token)>;
using BearerAuthenticatedHook =
    std::function<void(const cx::http::Request&, const BearerPrincipal&)>;

struct BearerOptions {
    // A complete HTTP WWW-Authenticate field value, for example
    // `Bearer realm="local-api"`. It is validated before middleware creation.
    std::string challenge = "Bearer";
    std::vector<std::string> required_scopes;
    BearerAuthenticatedHook on_authenticated;
};

// Creates HTTP middleware for the Authorization: Bearer scheme. A missing or
// invalid credential returns 401, while a valid principal lacking any required
// scope returns 403. The resolver is called only for syntactically valid bearer
// credentials. The optional hook can observe the resolved principal; its
// exceptions are converted to a generic 500 response.
[[nodiscard]] ::cx::Result<cx::http::Middleware, cx::http::MiddlewareError>
bearer_middleware(BearerResolver resolver, BearerOptions options = {});

} // namespace cx::api
