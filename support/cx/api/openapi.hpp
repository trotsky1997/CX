// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/app.hpp>
#include <cx/api/openapi_examples.hpp>
#include <cx/json.hpp>

#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cx::api {

enum class OpenApiSecuritySchemeType { bearer, basic, api_key };
enum class OpenApiApiKeyLocation { header, query, cookie };

/// Declarative OpenAPI metadata only; this does not configure runtime authentication.
struct OpenApiSecurityScheme {
    std::string name;
    OpenApiSecuritySchemeType type = OpenApiSecuritySchemeType::bearer;
    std::string bearer_format;
    OpenApiApiKeyLocation api_key_location = OpenApiApiKeyLocation::header;
    std::string api_key_name;
    std::string description;
};

/// A scheme name mapped to its required OAuth scopes. HTTP and apiKey schemes
/// use an empty scope list.
using OpenApiSecurityRequirement = std::map<std::string, std::vector<std::string>>;

struct OpenApiInfo {
    std::string title;
    std::string version;
    std::string description;
    std::vector<OpenApiSecurityScheme> security_schemes;
    std::vector<OpenApiSecurityRequirement> security;
    /// Presence overrides global security for that operation ID. An empty list
    /// explicitly marks the operation public.
    std::map<std::string, std::vector<OpenApiSecurityRequirement>> operation_security;
    OpenApiExamples examples;
};

struct OpenApiError {
    std::string detail;
};

/// Generates an OpenAPI 3.1 document from route metadata.
/// Named component schemas are supplied as a name-to-schema object. Local
/// references rooted at #/ are rebased under #/components/schemas/.
cx::json::value openapi_document(
    std::span<const RouteSpec> routes,
    OpenApiInfo info,
    cx::json::value schemas = cx::json::object{});

/// App convenience overload, if App exposes the metadata described above.
cx::json::value openapi_document(
    const App& app,
    OpenApiInfo info,
    cx::json::value schemas = cx::json::object{});

} // namespace cx::api
