// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/app.hpp>
#include <cx/http/conditions.hpp>

#include <functional>
#include <string>
#include <vector>

namespace cx::api {

// Return the application's current tag for the selected resource representation.
// The provider runs before the handler, including for conditional requests.
using EntityTagProvider = std::function<cx::http::EntityTag(const RequestContext&)>;

// Serialize an opaque tag, including its quotes and optional weak prefix.
// Throws std::invalid_argument if the supplied tag cannot be represented.
[[nodiscard]] std::string entity_tag_value(const cx::http::EntityTag& tag);

// Metadata for the conditional request headers and ETag response header.
[[nodiscard]] std::vector<ParameterSpec> conditional_parameters();
[[nodiscard]] ResponseHeaderSpec etag_response_header();

// Wrap a handler using an application-owned tag. The resource must exist when
// the provider is called. Resolve missing resources before applying this wrapper.
// The provider and handler must agree on the selected representation and version.
// For mutations, the application must enforce the version check atomically with
// the write if concurrent changes are possible.
[[nodiscard]] Handler conditional(EntityTagProvider provider, Handler handler);
[[nodiscard]] Handler conditional(cx::http::EntityTag tag, Handler handler);

// Register an ordinary App route with conditional handling and schema metadata.
// Existing response descriptions and metadata are retained.
[[nodiscard]] std::expected<void, AppError> add_conditional_route(
    App& app, RouteSpec spec, EntityTagProvider provider, Handler handler);
[[nodiscard]] std::expected<void, AppError> add_conditional_route(
    App& app, RouteSpec spec, cx::http::EntityTag tag, Handler handler);

} // namespace cx::api
