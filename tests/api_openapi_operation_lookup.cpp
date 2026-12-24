// SPDX-License-Identifier: Apache-2.0
#include <cx/api/openapi_operation_lookup.hpp>

#include <cassert>
#include <string>
#include <utility>

namespace {
using namespace cx::api;
using cx::json::array;
using cx::json::object;
using cx::json::value;
using Code = OpenApiOperationLookupErrorCode;

const value& member(const value& item, const std::string& key) {
    return item.as<object>().at(key);
}

void test_registered_operations() {
    auto snapshot = [] {
        App app;
        RouteSpec route;
        route.method = "POST";
        route.path = "/items/{id}";
        route.operation_id = "createItem";
        route.parameters.push_back({"id", ParameterLocation::path, true, object{{"type", "string"}}, "Item ID"});
        route.parameters.push_back({"verbose", ParameterLocation::query, false, object{{"type", "boolean"}}, "Verbose output"});
        route.request_body = BodySpec{"application/json", object{{"$ref", "#/components/schemas/Item"}}, true};
        ResponseSpec success;
        success.status = 201;
        success.description = "Created";
        success.body = BodySpec{"application/json", object{{"$ref", "#/components/schemas/Item"}}, false};
        success.additional_bodies.push_back({"text/plain", object{{"type", "string"}}, false});
        success.headers.push_back({"X-Trace", false, object{{"type", "string"}}, "Trace ID"});
        route.responses.push_back(std::move(success));
        route.responses.push_back({404, "Not found", {}, {}, {}});
        auto added = app.add(std::move(route), [](const RequestContext&) { return cx::http::Response{}; });
        assert(added);

        RouteSpec hidden;
        hidden.path = "/internal";
        hidden.operation_id = "internal";
        hidden.include_in_schema = false;
        auto hidden_added = app.add(std::move(hidden), [](const RequestContext&) { return cx::http::Response{}; });
        assert(hidden_added);

        OpenApiInfo info;
        info.title = "Test API";
        info.version = "1";
        value schemas = object{{"Item", object{{"type", "object"}, {"properties", object{{"name", object{{"type", "string"}}}}}}}};
        return OpenApiOperationLookup::from_app(app, std::move(info), std::move(schemas));
    }();
    assert(snapshot);
    auto by_id = snapshot->by_operation_id("createItem");
    auto by_path = snapshot->by_path_method("/items/{id}", "pOsT");
    assert(by_id && by_path);
    assert(by_id->path == "/items/{id}" && by_id->method == "post");
    assert(by_path->operation_id == "createItem");
    const auto& operation = by_id->operation;
    assert(member(operation, "parameters").as<array>().size() == 2);
    const auto& request = member(operation, "requestBody");
    assert(member(request, "required").as<bool>());
    const auto& request_schema = member(member(member(request, "content"), "application/json"), "schema");
    assert(member(request_schema, "$ref").as<std::string>() == "#/components/schemas/Item");
    const auto& responses = member(operation, "responses");
    const auto& created = member(responses, "201");
    assert(member(created, "content").as<object>().size() == 2);
    assert(member(created, "headers").as<object>().contains("X-Trace"));
    assert(member(responses, "404").is<object>());
    assert(member(member(by_id->components, "schemas"), "Item").is<object>());

    auto hidden = snapshot->by_operation_id("internal");
    assert(!hidden && hidden.error().code == Code::unknown_operation);
    auto missing = snapshot->by_path_method("/items/42", "POST");
    assert(!missing && missing.error().code == Code::unknown_operation);
    auto method = snapshot->by_path_method("/items/{id}", "CONNECT");
    assert(!method && method.error().code == Code::unsupported_method);
    snapshot = std::unexpected(OpenApiOperationLookupError{Code::unknown_operation, "released"});
    assert(member(by_id->operation, "operationId").as<std::string>() == "createItem");
}

void test_document_errors_and_context() {
    value duplicate = object{{"paths", object{
        {"/a", object{{"get", object{{"operationId", "same"}}}}},
        {"/b", object{{"post", object{{"operationId", "same"}}}}}
    }}};
    auto result = OpenApiOperationLookup::from_document(duplicate);
    assert(!result && result.error().code == Code::duplicate_operation_id);
    auto invalid = OpenApiOperationLookup::from_document(object{{"paths", array{}}});
    assert(!invalid && invalid.error().code == Code::invalid_document);
    auto missing_id = OpenApiOperationLookup::from_document(object{{"paths", object{
        {"/a", object{{"get", object{}}}}
    }}});
    assert(!missing_id && missing_id.error().code == Code::invalid_document);

    value document = object{{"paths", object{{"/a", object{
        {"parameters", array{object{{"$ref", "#/components/parameters/Token"}}}},
        {"get", object{{"operationId", "read"}, {"responses", object{
            {"default", object{{"$ref", "https://example.invalid/response"}}}
        }}}}
    }}}}, {"components", object{{"parameters", object{{"Token", object{{"name", "token"}}}}}}}};
    auto lookup = OpenApiOperationLookup::from_document(document);
    assert(lookup);
    document = object{};
    auto operation = lookup->by_operation_id("read");
    assert(operation);
    assert(member(operation->path_item_metadata, "parameters").as<array>().size() == 1);
    assert(member(operation->components, "parameters").as<object>().contains("Token"));
    const auto& response = member(member(operation->operation, "responses"), "default");
    assert(member(response, "$ref").as<std::string>() == "https://example.invalid/response");
}
} // namespace

int main() {
    test_registered_operations();
    test_document_errors_and_context();
}
