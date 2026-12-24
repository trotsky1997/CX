// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/app.hpp>
#include <cx/http/negotiate.hpp>

#include <expected>
#include <string>
#include <vector>

namespace cx::api {

// A representation owns its declared media type and the handler that produces it.
// The handler's Response is returned unchanged except for Content-Type and Vary.
struct NegotiatedResponseRepresentation {
    BodySpec body;
    Handler handler;
};

// Register one route backed by multiple representation handlers. Core HTTP Accept
// negotiation selects the handler. An unmatched Accept field produces 406.
// Response metadata is generated from the representation list.
std::expected<void, AppError> add_negotiated_response(
    App& app, RouteSpec route,
    std::vector<NegotiatedResponseRepresentation> representations,
    unsigned status = 200, std::string description = "OK",
    cx::http::NegotiationOptions options = {});

} // namespace cx::api
