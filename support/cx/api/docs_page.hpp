// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/openapi.hpp>

#include <expected>
#include <optional>
#include <span>
#include <string>

namespace cx::api {

struct DocsPageOptions {
    std::string path="/docs";
    std::optional<std::string> openapi_path;
    bool interactive_requests=false;
};

/// Renders a self-contained reference for public routes.
/// The optional link and interactive requests stay within local application paths.
std::string render_docs_page(std::span<const RouteSpec> routes,const OpenApiInfo& info,
                             const DocsPageOptions& options);
std::string render_docs_page(std::span<const RouteSpec> routes,
                             const OpenApiInfo& info,
                             bool link_openapi=false,
                             bool interactive_requests=false);

/// Register the documentation endpoint from the currently registered public routes.
/// Register application routes before calling this function.
std::expected<void,AppError> mount_docs(App& app,OpenApiInfo info,DocsPageOptions options);
std::expected<void,AppError> mount_docs(App& app,OpenApiInfo info,
                                       bool link_openapi=false,
                                       bool interactive_requests=false);

} // namespace cx::api
