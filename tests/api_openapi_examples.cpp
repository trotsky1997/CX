// SPDX-License-Identifier: Apache-2.0
#include <cx/api/openapi.hpp>
#include <cx/api/openapi_examples.hpp>

#include <cassert>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using cx::api::BodySpec;
using cx::api::OpenApiExample;
using cx::api::OpenApiExampleReference;
using cx::api::OpenApiExamples;
using cx::api::OpenApiInfo;
using cx::api::OpenApiOperationExamples;
using cx::api::ResponseSpec;
using cx::api::RouteSpec;

RouteSpec sample_route() {
    RouteSpec route;
    route.method = "POST";
    route.path = "/items/{item_id}";
    route.operation_id = "update_item";
    route.request_body = BodySpec{"application/json", cx::json::object{{"type", "object"}}, true};
    ResponseSpec response;
    response.status = 200;
    response.description = "Updated item";
    response.body = BodySpec{"application/json", cx::json::object{{"type", "object"}}, false};
    response.additional_bodies.push_back(BodySpec{"application/problem+json", cx::json::object{{"type", "object"}}, false});
    route.responses.push_back(std::move(response));
    return route;
}

cx::json::value document_for(const RouteSpec& route) {
    OpenApiInfo info;
    info.title = "Example API";
    info.version = "1";
    return cx::api::openapi_document(std::span<const RouteSpec>(&route, 1), std::move(info));
}

void supports_named_request_and_response_examples() {
    auto route = sample_route();
    auto document = document_for(route);
    OpenApiExamples examples;
    OpenApiOperationExamples operation;
    operation.request["application/json"].emplace("minimal", OpenApiExample{
        "Minimal request", "Small payload", cx::json::object{{"name", "A"}}, {}});
    operation.request["application/json"].emplace("stored", OpenApiExampleReference{
        "#/components/examples/StoredRequest"});
    operation.responses["200"]["application/json"].emplace("success", OpenApiExample{
        "Successful response", {}, cx::json::object{{"id", 7}}, {}});
    operation.responses["200"]["application/problem+json"].emplace("problem", OpenApiExample{
        {}, {}, cx::json::value{}, "https://example.test/problem.json"});
    examples.emplace("update_item", std::move(operation));

    cx::api::apply_openapi_examples(document, std::span<const RouteSpec>(&route, 1), examples);
    const auto& media = document.at("paths").at("/items/{item_id}").at("post")
        .at("requestBody").at("content").at("application/json");
    assert(media.at("schema").at("$ref").as<std::string>().size() > 0);
    assert(media.at("examples").at("minimal").at("value").at("name").as<std::string>() == "A");
    assert(media.at("examples").at("stored").at("$ref").as<std::string>() == "#/components/examples/StoredRequest");

    const auto& response = document.at("paths").at("/items/{item_id}").at("post")
        .at("responses").at("200");
    assert(response.at("description").as<std::string>() == "Updated item");
    assert(response.at("content").at("application/json").at("examples").at("success")
        .at("value").at("id").as<int>() == 7);
    assert(response.at("content").at("application/problem+json").at("examples").at("problem")
        .at("externalValue").as<std::string>() == "https://example.test/problem.json");
}

void rejects_unknown_media_and_invalid_example_conflicts() {
    auto route = sample_route();
    auto document = document_for(route);
    OpenApiExamples examples;
    examples["update_item"].request["text/plain"].emplace("plain", OpenApiExample{});
    bool threw = false;
    try {
        cx::api::apply_openapi_examples(document, std::span<const RouteSpec>(&route, 1), examples);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    assert(threw);

    auto conflict_document = document_for(route);
    OpenApiExamples conflict;
    conflict["update_item"].request["application/json"].emplace("bad", OpenApiExample{
        {}, {}, cx::json::object{{"x", 1}}, "https://example.test/value.json"});
    threw = false;
    try {
        cx::api::apply_openapi_examples(conflict_document, std::span<const RouteSpec>(&route, 1), conflict);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    assert(threw);
}
} // namespace

int main() {
    supports_named_request_and_response_examples();
    rejects_unknown_media_and_invalid_example_conflicts();
}
