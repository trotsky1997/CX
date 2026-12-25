// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/openapi.hpp>

#include <expected>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::api {

enum class OpenApiOperationLookupErrorCode {
    invalid_document,
    duplicate_operation_id,
    duplicate_path_method,
    unknown_operation,
    unsupported_method
};

struct OpenApiOperationLookupError {
    OpenApiOperationLookupErrorCode code;
    std::string detail;
};

/// An independent snapshot of an operation and its document context.
/// References remain in their original form. Components contains the complete
/// components object, including schemas referenced transitively by the operation.
struct OpenApiOperation {
    std::string operation_id;
    std::string path;
    std::string method; // Lowercase OpenAPI method name.
    cx::json::value operation;
    cx::json::value path_item_metadata; // Path Item fields excluding HTTP operations.
    cx::json::value components;
};

/// Lightweight owning identity for browsing indexed operations.
struct OpenApiOperationSummary {
    std::string operation_id;
    std::string path;
    std::string method;
};

/// Owns an index of the operations in an OpenAPI document. Returned operations
/// remain valid after the index, source document, or App is destroyed.
class OpenApiOperationLookup {
public:
    static std::expected<OpenApiOperationLookup, OpenApiOperationLookupError>
    from_document(const cx::json::value& document);

    static std::expected<OpenApiOperationLookup, OpenApiOperationLookupError>
    from_app(const App& app, OpenApiInfo info,
             cx::json::value schemas = cx::json::object{});

    std::expected<OpenApiOperation, OpenApiOperationLookupError>
    by_operation_id(std::string_view operation_id) const;

    /// Paths are matched literally. HTTP method names are ASCII case-insensitive.
    std::expected<OpenApiOperation, OpenApiOperationLookupError>
    by_path_method(std::string_view path, std::string_view method) const;

    /// Return operation identities in lexicographic operation ID order.
    /// The returned strings own their data; operation bodies remain queryable
    /// by ID or path/method without copying them into this summary.
    [[nodiscard]] std::vector<OpenApiOperationSummary> operations() const;

private:
    OpenApiOperationLookup() = default;
    std::map<std::string, OpenApiOperation, std::less<>> operations_;
    std::map<std::pair<std::string, std::string>, std::string> paths_;
};

} // namespace cx::api
