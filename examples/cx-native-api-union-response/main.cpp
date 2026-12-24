// SPDX-License-Identifier: Apache-2.0
#include <cx/api.hpp>
#include <cx/api/response_models.hpp>
#include <cx/http/model.hpp>
#include <cx/model.hpp>

#include <cassert>
#include <iostream>
#include <string>
#include <utility>
#include <variant>

struct ItemFound {
    std::string kind = "found";
    std::string name;
    static constexpr auto cx_fields() {
        return cx::model::fields(
            cx::model::field<&ItemFound::kind>("kind"),
            cx::model::field<&ItemFound::name>("name"));
    }
};

struct ItemMissing {
    std::string kind = "missing";
    std::string message;
    static constexpr auto cx_fields() {
        return cx::model::fields(
            cx::model::field<&ItemMissing::kind>("kind"),
            cx::model::field<&ItemMissing::message>("message"));
    }
};

using ItemResult = std::variant<ItemFound, ItemMissing>;

int main() {
    cx::api::App app;
    cx::api::RouteSpec route;
    route.path = "/items/{id}";
    route.operation_id = "getItemResult";
    route.summary = "Return a found or missing item";
    route.parameters.push_back({"id",cx::api::ParameterLocation::path,true,
        cx::json::object{{"type","string"}},"Item identity"});

    auto added = cx::api::add_response_model<ItemResult>(app, std::move(route),
        [](const cx::api::RequestContext& context) -> ItemResult {
            if (context.path_param("id") == "42")
                return ItemFound{"found", "Example"};
            return ItemMissing{"missing", "Item not found"};
        });
    if (!added) {
        std::cerr << added.error().detail << '\n';
        return 1;
    }

    const cx::api::OpenApiInfo info{"CX union responses", "1.0", "Typed union response example"};
    auto exposed = cx::api::expose_openapi(app, info);
    if (!exposed) {
        std::cerr << exposed.error().detail << '\n';
        return 1;
    }

    cx::api::TestClient client(app);
    const auto found=client.send(cx::api::TestRequest("GET","/items/42"));
    assert(found && found->response.status==200);
    const auto found_json=cx::api::TestClient::json(*found);
    assert(found_json && found_json->at("index").integer()==0);
    assert(found_json->at("value").at("name").as<std::string>()=="Example");

    const auto missing=client.send(cx::api::TestRequest("GET","/items/99"));
    assert(missing && missing->response.status==200);
    const auto missing_json=cx::api::TestClient::json(*missing);
    assert(missing_json && missing_json->at("index").integer()==1);
    assert(missing_json->at("value").at("message").as<std::string>()=="Item not found");

    const auto document=client.send(cx::api::TestRequest("GET","/openapi.json"));
    assert(document && document->response.status==200);
    const auto doc=cx::api::TestClient::json(*document);
    assert(doc && doc->at("paths").as<cx::json::object>().contains("/items/{id}"));
    assert(cx::json::stringify(*doc).find("\"oneOf\"")!=std::string::npos);
    return 0;
}
