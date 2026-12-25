// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/json.hpp>

#include <expected>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace cx::api {

/// Failure while resolving or indexing local OpenAPI component schema references.
enum class OpenApiSchemaRefsErrorCode {
    invalid_document,
    invalid_components,
    invalid_schema,
    malformed_reference,
    missing_schema,
    reference_cycle
};

struct OpenApiSchemaRefsError {
    OpenApiSchemaRefsErrorCode code = OpenApiSchemaRefsErrorCode::invalid_document;
    std::string reference;
    std::string detail;
};

/// A fully owned snapshot of the local component schemas and their usages.
/// Keys in schemas and usages are decoded component names. Usage strings are
/// JSON-pointer-like locations in the input document, sorted lexicographically.
struct OpenApiSchemaRefsReport {
    std::map<std::string, cx::json::value> schemas;
    std::map<std::string, std::vector<std::string>> usages;
};

/// Projects the component schemas and records reference occurrences throughout
/// the input document, including inside component schemas. Only references
/// rooted at #/components/schemas/ are accepted. Component projection is
/// recursive and reports cycles rather than returning a partially resolved
/// tree. Projected $ref objects with sibling fields fail with invalid_schema
/// at that object location; siblings must not be silently discarded.
/// The report is not a full OpenAPI/JSON Schema validator.
std::expected<OpenApiSchemaRefsReport, OpenApiSchemaRefsError>
openapi_schema_refs(const cx::json::value& document);

/// Decode one JSON Pointer reference to a local component schema name.
/// The accepted form is exactly #/components/schemas/<one-token>; JSON Pointer
/// URI percent escapes in the name token are decoded before JSON Pointer
/// escapes ~0 and ~1; malformed escapes are rejected.
std::expected<std::string, OpenApiSchemaRefsError>
openapi_schema_ref_name(std::string_view reference);

} // namespace cx::api
