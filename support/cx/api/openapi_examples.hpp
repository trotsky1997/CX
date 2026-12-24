// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/app.hpp>
#include <cx/json.hpp>

#include <map>
#include <span>
#include <string>
#include <string_view>
#include <variant>

namespace cx::api {

/// Inline OpenAPI Example Object. `value` and `external_value` are mutually exclusive.
struct OpenApiExample {
    std::string summary;
    std::string description;
    cx::json::value value;
    std::string external_value;
};

/// A local or remote OpenAPI Reference Object for an Example component.
struct OpenApiExampleReference {
    std::string ref;
};

using OpenApiExampleEntry = std::variant<OpenApiExample, OpenApiExampleReference>;
using OpenApiMediaExamples = std::map<std::string, OpenApiExampleEntry>;

/// Examples attached to one operation's request body and response media types.
/// Response keys are HTTP status codes as decimal strings.
struct OpenApiOperationExamples {
    std::map<std::string, OpenApiMediaExamples> request;
    std::map<std::string, std::map<std::string, OpenApiMediaExamples>> responses;
};

/// Operation ID to examples mapping. It is applied to an existing OpenAPI
/// document so route-generated parameters, schemas, responses, and other data
/// remain intact.
using OpenApiExamples = std::map<std::string, OpenApiOperationExamples>;

/// Adds example objects to the request and response media entries generated
/// from the supplied routes. The document must be the corresponding result of
/// openapi_document; unknown operation IDs or missing media entries are errors.
void apply_openapi_examples(cx::json::value& document,
                            std::span<const RouteSpec> routes,
                            const OpenApiExamples& examples);

} // namespace cx::api
