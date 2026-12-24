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

/// Resolves every local schema reference in an OpenAPI document and records
/// every reference occurrence, including occurrences inside component schemas.
/// Only references rooted at #/components/schemas/ are accepted. Resolution is
/// recursive and reports cycles rather than returning a partially resolved tree.
std::expected<OpenApiSchemaRefsReport, OpenApiSchemaRefsError>
openapi_schema_refs(const cx::json::value& document);

/// Decode one JSON Pointer reference to a local component schema name.
/// The accepted form is exactly #/components/schemas/<one-token>; JSON Pointer
/// escapes ~0 and ~1 are decoded, and malformed escapes are rejected.
std::expected<std::string, OpenApiSchemaRefsError>
openapi_schema_ref_name(std::string_view reference);

} // namespace cx::api
