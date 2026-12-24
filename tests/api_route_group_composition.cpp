// SPDX-License-Identifier: Apache-2.0
#include <cx/api/route_group_composition.hpp>
#include <cx/api/openapi.hpp>
#include <cx/api.hpp>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace cx::api;

template<class T> void require(const T& condition, std::string_view message) {
    if (!condition) throw std::runtime_error(std::string(message));
}

RouteSpec route(std::string method, std::string path, std::string operation) {
    RouteSpec spec;
    spec.method = std::move(method);
    spec.path = std::move(path);
    spec.operation_id = std::move(operation);
    return spec;
}

ParameterSpec parameter(std::string name, ParameterLocation location, bool required,
                        std::string description = {}) {
    return {std::move(name), location, required, cx::json::object{{"type", "string"}},
            std::move(description)};
}

cx::http::Response text(std::string_view value) {
    cx::http::Response response;
    response.status = 200;
    for (char c : value) response.body.push_back(static_cast<std::byte>(c));
    return response;
}

std::string body(const cx::http::Response& response) {
    std::string result;
    for (auto byte : response.body) result.push_back(static_cast<char>(std::to_integer<unsigned char>(byte)));
    return result;
}

cx::http::Response send(const App& app, std::string method, std::string path) {
    auto result = TestClient(app).send(TestRequest(std::move(method), std::move(path)));
    require(result, "in-process request failed");
    return std::move(result->response);
}

void nested_composition() {
    App app;
    {
        RouteGroupOptions outer;
        outer.prefix = "/orgs/{org}";
        outer.operation_id_prefix = "org.";
        outer.tags = {"org", "shared"};
        outer.parameters = {parameter("org", ParameterLocation::path, true),
                            parameter("X-Tenant", ParameterLocation::header, true, "outer")};
        RouteGroupComposition composition(std::move(outer));
        auto& items = composition.group({"/items", "items.", {"shared", "items"},
            {parameter("x-tenant", ParameterLocation::header, true, "items")}});
        auto spec = route("GET", "/{id}", "get");
        spec.tags = {"detail", "items"};
        spec.parameters = {parameter("id", ParameterLocation::path, true),
                           parameter("X-TENANT", ParameterLocation::header, false, "route")};
        items.add(std::move(spec), [](const RequestContext& context) {
            require(context.path_param("org") == "acme", "outer path binding");
            require(context.path_param("id") == "42", "inner path binding");
            return text("item");
        });
        items.group({"/status", "status.", {}, {}}).add(route("GET", "/", "index"),
            [](const RequestContext&) { return text("status"); });
        require(composition.register_into(app), "register nested composition");
    }
    auto response = send(app, "GET", "/orgs/acme/items/42");
    require(response.status == 200 && body(response) == "item", "nested dispatch");
    require(body(send(app, "GET", "/orgs/acme/items/status")) == "status", "group root dispatch");
    require(app.routes().size() == 2, "registered route count");
    const auto& spec = app.routes().front();
    require(spec.path == "/orgs/{org}/items/{id}" && spec.operation_id == "org.items.get", "qualified metadata");
    require(spec.tags == std::vector<std::string>{"org", "shared", "items", "detail"}, "stable tags");
    require(spec.parameters.size() == 3 && spec.parameters[1].name == "X-TENANT" &&
            !spec.parameters[1].required && spec.parameters[1].description == "route", "parameter override");
    auto document = openapi_document(app, {"Composition API", "1.0", {}});
    const auto& operation = document.at("paths").at("/orgs/{org}/items/{id}").at("get");
    require(operation.at("operationId").as<std::string>() == "org.items.get", "OpenAPI operation ID");
    require(operation.at("tags").as<cx::json::array>().size() == 4, "OpenAPI tags");
    const auto& parameters = operation.at("parameters").as<cx::json::array>();
    require(parameters.size() == 3 && parameters[1].at("in").as<std::string>() == "header" &&
            !parameters[1].at("required").as<bool>(), "OpenAPI parameter override");
}

void parent_and_reuse() {
    App first;
    App second;
    auto parent = RouteGroup::create(first, {"/api", "api.", {"api"}, {}});
    require(parent, "parent group");
    RouteGroupComposition composition({"/v1", "v1.", {"v1"}, {}});
    auto owned = std::make_shared<std::string>("owned");
    composition.add(route("GET", "/", "index"), [owned](const RequestContext&) { return text(*owned); });
    require(composition.register_into(*parent), "register into parent");
    require(composition.register_into(second), "reuse description");
    require(body(send(first, "GET", "/api/v1")) == "owned", "parent prefix");
    require(body(send(second, "GET", "/v1")) == "owned", "independent registration");
    require(first.routes().front().operation_id == "api.v1.index", "parent operation prefix");
    require(second.routes().front().operation_id == "v1.index", "independent operation prefix");
    auto duplicate = composition.register_into(*parent);
    require(!duplicate && first.routes().size() == 1, "existing conflict");
}

void conflicts_and_invalid_groups() {
    App app;
    auto handler = [](const RequestContext&) { return text("ok"); };
    RouteGroupComposition conflict({"/api", "", {}, {}});
    conflict.add(route("GET", "/item", "first"), handler);
    conflict.group({"/item", "", {}, {}}).add(route("GET", "/", "second"), handler);
    auto result = conflict.register_into(app);
    require(!result && result.error().code == AppErrorCode::invalid_metadata && app.routes().empty(),
            "exact path conflict detected before registration");

    RouteGroupComposition methods({"/api", "", {}, {}});
    methods.add(route("GET", "/item", "get"), handler);
    methods.group({"/item", "", {}, {}}).add(route("POST", "/", "post"), handler);
    require(methods.register_into(app), "different methods on same path");
    require(body(send(app, "GET", "/api/item")) == "ok", "GET dispatch");
    require(body(send(app, "POST", "/api/item")) == "ok", "POST dispatch");

    App other;
    RouteGroupComposition duplicate_id;
    duplicate_id.add(route("GET", "/a", "same"), handler);
    duplicate_id.group({"/b", "", {}, {}}).add(route("GET", "/", "same"), handler);
    auto id_error = duplicate_id.register_into(other);
    require(!id_error && id_error.error().code == AppErrorCode::duplicate_operation && other.routes().empty(),
            "duplicate operation IDs");

    RouteGroupComposition invalid;
    invalid.add(route("GET", "/ok", "ok"), handler);
    invalid.group({"/bad/", "", {}, {}});
    auto invalid_result = invalid.register_into(other);
    require(!invalid_result && other.routes().empty(), "invalid nested group rejected before insertion");

    RouteGroupComposition empty_handler;
    auto empty_result = empty_handler.add(route("GET", "/empty", "empty"), {});
    require(!empty_result && empty_result.error().code == AppErrorCode::empty_handler,
            "empty handler rejected");
}
} // namespace

int main() {
    nested_composition();
    parent_and_reuse();
    conflicts_and_invalid_groups();
}
