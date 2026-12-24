// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/openapi.hpp>
#include <cx/model/schema.hpp>

#include <expected>
#include <span>
#include <string>
#include <vector>

namespace cx::api {

struct OpenApiComponentSchema {
    std::string name;
    cx::json::value schema;
};

struct OpenApiComponentsError {
    std::string name;
    std::string detail;
};

/// Generate an explicitly named component from the cx model wire schema.
template<class T>
OpenApiComponentSchema openapi_model_component(std::string name,
                                               cx::model::options config = {}) {
    return {std::move(name), cx::model::impl::schema<T>(config)};
}

/// Assemble named schemas for the schemas argument of openapi_document.
/// Local references in each input are resolved against that input. Referenced
/// subschemas receive deterministic component names. Identical duplicate names
/// are accepted; conflicting definitions produce an error.
std::expected<cx::json::value, OpenApiComponentsError>
openapi_components(std::span<const OpenApiComponentSchema> schemas);

std::expected<cx::json::value, OpenApiComponentsError>
openapi_document_with_components(std::span<const RouteSpec> routes,
                                 OpenApiInfo info,
                                 std::span<const OpenApiComponentSchema> schemas);

std::expected<cx::json::value, OpenApiComponentsError>
openapi_document_with_components(const App& app, OpenApiInfo info,
                                 std::span<const OpenApiComponentSchema> schemas);

} // namespace cx::api
