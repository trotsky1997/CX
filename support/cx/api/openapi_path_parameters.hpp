// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/app.hpp>

#include <vector>

namespace cx::api {

/// Returns the path parameters declared by a route's template and metadata.
/// Every template parameter must have exactly one ParameterSpec with location
/// path. Returned path parameters are always required, as OpenAPI requires.
/// Throws std::invalid_argument for malformed templates, duplicates, or a
/// mismatch between the template and path ParameterSpecs.
[[nodiscard]] std::vector<ParameterSpec> openapi_path_parameters(const RouteSpec& route);

} // namespace cx::api
