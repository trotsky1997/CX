// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/app.hpp>
#include <cx/http/negotiate.hpp>

namespace cx::api {

struct ResponseRepresentation {
    BodySpec body;
    Handler handler;
};

// Registers a single route with multiple explicitly declared representations.
// Core HTTP chooses one using the request's Accept field. The chosen response
// receives its declared Content-Type; errors use Problem Details. The response
// metadata is derived from the same list and includes 400/406/500.
std::expected<void,AppError> add_negotiated(
    App& app,RouteSpec route,std::vector<ResponseRepresentation> representations,
    unsigned status=200,std::string description="OK",
    cx::http::NegotiationOptions options={});

} // namespace cx::api
