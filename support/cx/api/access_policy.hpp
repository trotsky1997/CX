// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/app.hpp>
#include <functional>
#include <optional>
#include <string>

namespace cx::api {

enum class AccessDecision {
    allow,
    authentication_required,
    forbidden
};

// The policy receives the same request context as the wrapped handler, including
// its request-scoped dependencies. A missing policy never grants access.
using AccessPolicy = std::function<AccessDecision(const RequestContext&)>;

// Wrap one route handler. The optional challenge is an explicit, complete
// WWW-Authenticate field value, emitted only for authentication_required.
// Policy and handler exceptions produce a generic problem response.
Handler authorize(Handler next, AccessPolicy policy,
                  std::optional<std::string> challenge = std::nullopt);

} // namespace cx::api
