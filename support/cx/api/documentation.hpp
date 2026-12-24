#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "openapi.hpp"

namespace cx::api {
// Register a documentation resource from the routes currently in the app.
// Register application routes first, then this endpoint.
std::expected<void, AppError> expose_openapi(
    App&, OpenApiInfo, std::string path = "/openapi.json");
}
