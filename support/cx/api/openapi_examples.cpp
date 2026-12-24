// SPDX-License-Identifier: Apache-2.0
#include "openapi_examples.hpp"

#include <set>
#include <stdexcept>
#include <utility>

namespace cx::api {
namespace {
using cx::json::array;
using cx::json::object;
using cx::json::value;

[[noreturn]] void invalid(std::string_view reason) {
    throw std::invalid_argument("OpenAPI examples: "+std::string(reason));
}

value example_json(const OpenApiExampleEntry& entry) {
    if (const auto* reference = std::get_if<OpenApiExampleReference>(&entry)) {
        if (reference->ref.empty()) invalid("empty example reference");
        return object{{"$ref", reference->ref}};
    }
    const auto& example = std::get<OpenApiExample>(entry);
    if (!example.external_value.empty() && !example.value.is<std::nullptr_t>())
        invalid("example value and externalValue are mutually exclusive");
    object result;
    if (!example.summary.empty()) result["summary"] = example.summary;
    if (!example.description.empty()) result["description"] = example.description;
    if (!example.external_value.empty()) result["externalValue"] = example.external_value;
    else result["value"] = example.value;
    return result;
}

value examples_json(const OpenApiMediaExamples& examples) {
    if (examples.empty()) invalid("media examples must not be empty");
    object result;
    for (const auto& [name, entry] : examples) {
        if (name.empty()) invalid("empty example name");
        result.emplace(name, example_json(entry));
    }
    return result;
}

object& require_object(value& item, std::string_view reason) {
    if (!item.is<object>()) invalid(reason);
    return item.as<object>();
}

object& require_media(value& content, const std::string& media_type) {
    auto& media = require_object(content, "content must be an object");
    auto found = media.find(media_type);
    if (found == media.end()) invalid("examples reference a missing media type");
    return require_object(found->second, "media entry must be an object");
}

void add_media_examples(value& content, const std::string& media_type,
                        const OpenApiMediaExamples& examples) {
    auto& media = require_media(content, media_type);
    if (media.contains("examples")) invalid("media type already has examples");
    media.emplace("examples", examples_json(examples));
}

std::string method_name(std::string method) {
    for (char& c : method) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return method;
}
}

void apply_openapi_examples(value& document, std::span<const RouteSpec> routes,
                            const OpenApiExamples& examples) {
    auto& root = require_object(document, "document must be an object");
    auto paths_it = root.find("paths");
    if (paths_it == root.end()) invalid("document has no paths");
    auto& paths = require_object(paths_it->second, "paths must be an object");

    std::map<std::string, std::pair<std::string, std::string>> operations;
    for (const auto& route : routes) {
        if (!route.include_in_schema) continue;
        operations.emplace(route.operation_id, std::make_pair(route.path, method_name(route.method)));
    }

    for (const auto& [operation_id, operation_examples] : examples) {
        auto operation_it = operations.find(operation_id);
        if (operation_it == operations.end()) invalid("examples reference an unknown operationId");
        auto path_it = paths.find(operation_it->second.first);
        if (path_it == paths.end()) invalid("route path is missing from document");
        auto& path_item = require_object(path_it->second, "path item must be an object");
        auto method_it = path_item.find(operation_it->second.second);
        if (method_it == path_item.end()) invalid("route operation is missing from document");
        auto& operation = require_object(method_it->second, "operation must be an object");

        if (!operation_examples.request.empty()) {
            auto body_it = operation.find("requestBody");
            if (body_it == operation.end()) invalid("request examples require a request body");
            auto& body = require_object(body_it->second, "requestBody must be an object");
            auto content_it = body.find("content");
            if (content_it == body.end()) invalid("requestBody has no content");
            for (const auto& [media_type, media_examples] : operation_examples.request)
                add_media_examples(content_it->second, media_type, media_examples);
        }

        if (!operation_examples.responses.empty()) {
            auto responses_it = operation.find("responses");
            if (responses_it == operation.end()) invalid("operation has no responses");
            auto& responses = require_object(responses_it->second, "responses must be an object");
            for (const auto& [status, media_examples] : operation_examples.responses) {
                auto response_it = responses.find(status);
                if (response_it == responses.end()) invalid("examples reference a missing response status");
                auto& response = require_object(response_it->second, "response must be an object");
                auto content_it = response.find("content");
                if (content_it == response.end()) invalid("response has no content");
                for (const auto& [media_type, entries] : media_examples)
                    add_media_examples(content_it->second, media_type, entries);
            }
        }
    }
}

} // namespace cx::api
