// SPDX-License-Identifier: Apache-2.0
#include "openapi_operation_lookup.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <utility>

namespace cx::api {
namespace {
using cx::json::array;
using cx::json::object;
using cx::json::value;
using Code = OpenApiOperationLookupErrorCode;
using Error = OpenApiOperationLookupError;

constexpr std::array<std::string_view, 8> methods{
    "get", "put", "post", "delete", "options", "head", "patch", "trace"
};

bool is_method(std::string_view name) {
    return std::find(methods.begin(), methods.end(), name) != methods.end();
}

std::string lowercase(std::string_view text) {
    std::string result(text);
    for (char& c : result) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
    }
    return result;
}

const value* field(const value& item, std::string_view key) {
    if (!item.is<object>()) return nullptr;
    const auto& fields = item.as<object>();
    const auto it = fields.find(std::string(key));
    return it == fields.end() ? nullptr : &it->second;
}

std::unexpected<Error> invalid(std::string detail) {
    return std::unexpected(Error{Code::invalid_document, std::move(detail)});
}
} // namespace

std::expected<OpenApiOperationLookup, OpenApiOperationLookupError>
OpenApiOperationLookup::from_document(const value& document) {
    const auto* paths = field(document, "paths");
    if (!paths || !paths->is<object>()) return invalid("OpenAPI paths must be an object");

    value components = object{};
    if (const auto* supplied = field(document, "components")) {
        if (!supplied->is<object>()) return invalid("OpenAPI components must be an object");
        components = *supplied;
    }

    OpenApiOperationLookup result;
    for (const auto& [path, item] : paths->as<object>()) {
        // OpenAPI permits extension fields in the Paths Object.
        if (path.starts_with("x-")) continue;
        if (path.empty() || path.front() != '/' || !item.is<object>())
            return invalid("Invalid OpenAPI path item: " + path);

        object metadata;
        for (const auto& [key, entry] : item.as<object>()) {
            if (!is_method(key)) {
                if (is_method(lowercase(key)))
                    return invalid("OpenAPI operation method must use lowercase at " + key + " " + path);
                metadata.emplace(key, entry);
            }
        }
        // Preserve path-level parameters, servers, references and extensions.
        for (const auto& [method, operation] : item.as<object>()) {
            if (!is_method(method)) continue;
            if (!operation.is<object>()) return invalid("Invalid operation at " + method + " " + path);
            const auto* id = field(operation, "operationId");
            if (!id || !id->is<std::string>() || id->as<std::string>().empty())
                return invalid("Missing or invalid operationId at " + method + " " + path);
            const auto& name = id->as<std::string>();
            if (result.operations_.contains(name))
                return std::unexpected(Error{Code::duplicate_operation_id, "Duplicate operationId: " + name});

            OpenApiOperation owned{name, path, method, operation, metadata, components};
            result.paths_.emplace(std::make_pair(path, method), name);
            result.operations_.emplace(name, std::move(owned));
        }
    }
    return result;
}

std::expected<OpenApiOperationLookup, OpenApiOperationLookupError>
OpenApiOperationLookup::from_app(const App& app, OpenApiInfo info, value schemas) {
    try {
        return from_document(openapi_document(app, std::move(info), std::move(schemas)));
    } catch (const std::invalid_argument& error) {
        return invalid(error.what());
    }
}

std::expected<OpenApiOperation, OpenApiOperationLookupError>
OpenApiOperationLookup::by_operation_id(std::string_view operation_id) const {
    const auto it = operations_.find(operation_id);
    if (it == operations_.end())
        return std::unexpected(Error{Code::unknown_operation, "Unknown operationId: " + std::string(operation_id)});
    return it->second;
}

std::expected<OpenApiOperation, OpenApiOperationLookupError>
OpenApiOperationLookup::by_path_method(std::string_view path, std::string_view method) const {
    const auto normalized = lowercase(method);
    if (!is_method(normalized))
        return std::unexpected(Error{Code::unsupported_method, "Unsupported HTTP method: " + std::string(method)});
    const auto it = paths_.find({std::string(path), normalized});
    if (it == paths_.end())
        return std::unexpected(Error{Code::unknown_operation, "Unknown operation: " + normalized + " " + std::string(path)});
    return operations_.at(it->second);
}

std::vector<OpenApiOperationSummary> OpenApiOperationLookup::operations() const {
    std::vector<OpenApiOperationSummary> result;
    result.reserve(operations_.size());
    for (const auto& [id, operation] : operations_)
        result.push_back({id, operation.path, operation.method});
    return result;
}

} // namespace cx::api
