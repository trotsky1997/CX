// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/app.hpp>
#include <expected>
#include <span>
#include <string>

namespace cx::api {

struct OpenApiClientError {
    std::string operation_id;
    std::string detail;
};

struct OpenApiClientSource {
    // A complete C++ header. Generated methods return the HTTP response unchanged.
    std::string header;
};

// Generates a header using the same route metadata supplied to openapi_document.
// Routes excluded from the schema are ignored. Unsupported metadata produces an
// error before any source is returned. The generated client borrows no route data.
std::expected<OpenApiClientSource, OpenApiClientError>
openapi_client_source(std::span<const RouteSpec> routes);

std::expected<OpenApiClientSource, OpenApiClientError>
openapi_client_source(const App& app);

} // namespace cx::api
