// SPDX-License-Identifier: Apache-2.0
#include <cx/api/openapi.hpp>
#include <cx/api/documentation.hpp>
#include <cassert>
#include <cx/model.hpp>

#include <span>
#include <string>
#include <vector>

namespace {
struct Widget {
    std::string name;
    static constexpr auto cx_fields() { return cx::model::fields(cx::model::field<&Widget::name>("name")); }
};

cx::api::RouteSpec route() {
    using namespace cx::api;
    RouteSpec r;
    r.method = "POST";
    r.path = "/widgets/{widget_id}";
    r.operation_id = "replaceWidget";
    r.summary = "Replace a widget";
    r.tags = {"widgets"};
    r.parameters.push_back(ParameterSpec{"widget_id", ParameterLocation::path, true,
                                         cx::json::object{{"type", "string"}}, "Widget identifier"});
    r.request_body = BodySpec{"application/json", cx::model::schema<Widget>(), true};
    r.responses.push_back(ResponseSpec{200, "Updated", BodySpec{"application/json", cx::model::schema<Widget>(), true}});
    return r;
}

bool generated_document_has_operation_and_schemas() {
    auto r = route();
    auto doc = cx::api::openapi_document(std::span<const cx::api::RouteSpec>(&r, 1), {"Widgets", "1.0", "API"},
        cx::json::object{{"Widget", cx::model::schema<Widget>()}});
    const auto& op = doc.at("paths").at("/widgets/{widget_id}").at("post");
    return doc.at("openapi").as<std::string>() == "3.1.0" &&
           op.at("operationId").as<std::string>() == "replaceWidget" &&
           op.at("parameters").as<cx::json::array>().size() == 1 &&
           op.at("requestBody").at("content").as<cx::json::object>().contains("application/json") &&
           op.at("responses").as<cx::json::object>().contains("200") && doc.at("components").at("schemas").as<cx::json::object>().contains("Widget");
}

bool rejects_duplicate_operation() {
    auto a = route();
    auto b = route();
    std::vector<cx::api::RouteSpec> routes{a, b};
    try { (void)cx::api::openapi_document(routes, {"Widgets", "1.0", {}}); }
    catch (const std::invalid_argument&) { return true; }
    return false;
}
} // namespace

int main() {
    cx::api::App app;
    auto spec=route();
    assert(app.add(std::move(spec),[](const cx::api::RequestContext&){ return cx::http::Response{}; }));
    assert(cx::api::expose_openapi(app,{"Widgets","1.0","API"}));
    cx::http::Request request; request.target="/openapi.json";
    auto response=app.dispatch(request);
    assert(response.status==200 && !response.body.empty());
    return generated_document_has_operation_and_schemas() && rejects_duplicate_operation() ? 0 : 1;
}
