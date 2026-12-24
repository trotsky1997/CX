// SPDX-License-Identifier: Apache-2.0
#include <cx/api/docs_page.hpp>
#include <cx/api/documentation.hpp>

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>

namespace {

void expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "Documentation test failed: " << message << '\n';
        std::exit(1);
    }
}

bool contains(std::string_view text, std::string_view fragment) {
    return text.find(fragment) != std::string_view::npos;
}

cx::api::RouteSpec sample_route() {
    using namespace cx::api;
    RouteSpec route;
    route.method = "POST";
    route.path = "/items/{id}";
    route.operation_id = "createItem";
    route.summary = "Create <item>";
    route.description = "A & B </script><script>alert(1)</script>";
    route.tags = {"catalog", "<private>"};
    route.parameters.push_back(ParameterSpec{
        "id\" onclick=\"bad", ParameterLocation::path, true,
        cx::json::object{{"type", "string"}}, "Identifier <b>text</b>"});
    route.request_body = BodySpec{
        "application/json", cx::json::object{{"type", "object"}, {"title", "<Item>"}}, true};
    route.responses.push_back(ResponseSpec{
        201, "Created & stored", BodySpec{
            "application/json", cx::json::object{{"type", "string"}}, false}});
    route.responses.back().headers.push_back({"Location",true,cx::json::object{{"type","string"}},"New resource URI"});
    return route;
}

// Populate the request's owning method and target fields.
template<class Request>
Request docs_request() {
    Request request{};
    if constexpr (requires { request.method = "GET"; }) request.method = "GET";
    if constexpr (requires { request.target = "/docs"; }) request.target = "/docs";
    else if constexpr (requires { request.path = "/docs"; }) request.path = "/docs";
    return request;
}

template<class Response>
unsigned response_status(const Response& response) {
    if constexpr (requires { response.status; }) return static_cast<unsigned>(response.status);
    else return static_cast<unsigned>(response.status_code);
}

void test_render() {
    using namespace cx::api;
    const auto route = sample_route();
    const std::vector<RouteSpec> routes{route};
    const OpenApiInfo info{"<API> & tools", "v\"1", "Docs <unsafe>"};
    const auto page = render_docs_page(routes, info, true);
    expect(page.starts_with("<!doctype html>"), "HTML document");
    expect(contains(page, "&lt;API&gt; &amp; tools"), "escaped title");
    expect(contains(page, "v&quot;1"), "escaped version");
    expect(contains(page, "Docs &lt;unsafe&gt;"), "escaped API description");
    expect(contains(page, "/items/{id}") && contains(page, ">POST</span>"), "method and path");
    expect(contains(page, "Create &lt;item&gt;"), "escaped summary");
    expect(contains(page, "&lt;/script&gt;&lt;script&gt;alert(1)&lt;/script&gt;"), "escaped script text");
    expect(!contains(page, "<script>alert(1)"), "no injected script");
    expect(contains(page, "id&quot; onclick=&quot;bad"), "escaped parameter name");
    expect(contains(page, "Identifier &lt;b&gt;text&lt;/b&gt;"), "escaped parameter description");
    expect(contains(page, "&lt;private&gt;"), "escaped tag");
    expect(contains(page, "&lt;Item&gt;"), "escaped schema data");
    expect(contains(page, "<details class=\"operation\">") && contains(page, "Parameters</h3>"), "expandable metadata");
    expect(contains(page, "Request body</h3>") && contains(page, "application/json"), "request body metadata");
    expect(contains(page, "Responses</h3>") && contains(page, "<code>201</code>"), "response status");
    expect(contains(page, "Created &amp; stored") && contains(page, "createItem"), "response and operation metadata");
    expect(contains(page,"Response headers") && contains(page,"Location"),"response header metadata");
    expect(contains(page, "id=\"search\"") && contains(page, "id=\"method-filter\""), "local filters");
    expect(contains(page, "href=\"/openapi.json\""), "optional local OpenAPI link");
    auto interactive=render_docs_page(routes,info,true,true);
    expect(contains(interactive,"class=\"request-form\"") && contains(interactive,"Send request"),"opt-in interactive form");
    expect(contains(interactive,"data-name=\"id&quot; onclick=&quot;bad\""),"interactive attribute escaping");
    const auto no_link = render_docs_page(routes, info);
    expect(!contains(no_link,"class=\"request-form\""),"interactive forms disabled by default");
    expect(!contains(no_link, "href=\"/openapi.json\""), "link omitted by default");
    const auto empty = render_docs_page({}, OpenApiInfo{"Empty", "1", ""});
    expect(contains(empty, "0 operations"), "empty route list");
}

void test_mount() {
    using namespace cx::api;
    App app;
    auto route=sample_route();
    route.parameters.front().name="id";
    const auto added = app.add(route, [](const RequestContext&) {
        return cx::http::Response{};
    });
    expect(added.has_value(), "application route registered");
    const auto mounted = mount_docs(app, OpenApiInfo{"Service", "1.0", ""}, true);
    expect(mounted.has_value(), "docs registered");
    const auto response = app.dispatch(docs_request<cx::http::Request>());
    expect(response_status(response) == 200, "docs response status");
    const auto content_type = response.headers.first("Content-Type");
    expect(content_type && *content_type == "text/html; charset=utf-8", "HTML content type");
    const auto nosniff = response.headers.first("X-Content-Type-Options");
    expect(nosniff && *nosniff == "nosniff", "nosniff header");
    const std::string body(reinterpret_cast<const char*>(response.body.data()), response.body.size());
    expect(contains(body, "/items/{id}") && contains(body, "createItem"), "served route metadata");
    expect(contains(body, "Service") && contains(body, "1.0"), "served API info");
    const auto duplicate = mount_docs(app, OpenApiInfo{"Other", "2", ""});
    expect(!duplicate.has_value(), "duplicate registration reports error");
    const auto second = app.dispatch(docs_request<cx::http::Request>());
    const std::string second_body(reinterpret_cast<const char*>(second.body.data()),second.body.size());
    expect(contains(second_body, "Service"), "response owns its snapshot");
}

void test_public_schema_and_custom_paths() {
    using namespace cx::api;
    App app;
    RouteSpec public_route;
    public_route.path="/public";
    public_route.operation_id="publicEndpoint";
    public_route.responses.push_back({200,"OK",{}});
    expect(app.add(public_route,[](const RequestContext&) { return cx::http::Response{}; }).has_value(),"public route");
    RouteSpec hidden;
    hidden.path="/hidden";
    hidden.operation_id="hiddenEndpoint";
    hidden.include_in_schema=false;
    expect(app.add(hidden,[](const RequestContext&) { return cx::http::Response{}; }).has_value(),"hidden route remains registered");

    OpenApiInfo info{"Service","1.0",{}};
    expect(expose_openapi(app,info,"/v1/openapi.json").has_value(),"custom JSON endpoint");
    DocsPageOptions options;
    options.path="/v1/reference";
    options.openapi_path="/v1/openapi.json";
    options.interactive_requests=true;
    expect(mount_docs(app,info,options).has_value(),"custom document endpoint");

    cx::http::Request request;
    request.target="/v1/reference";
    const auto page=app.dispatch(request);
    const std::string rendered(reinterpret_cast<const char*>(page.body.data()),page.body.size());
    expect(page.status==200 && contains(rendered,"href=\"/v1/openapi.json\""),"custom link");
    expect(contains(rendered,"/public") && !contains(rendered,"hiddenEndpoint"),"public-only page");

    request.target="/v1/openapi.json";
    const auto document=app.dispatch(request);
    const std::string json(reinterpret_cast<const char*>(document.body.data()),document.body.size());
    const auto parsed=cx::json::parse(json);
    expect(parsed.has_value(),"served JSON document");
    const auto& paths=parsed->at("paths").as<cx::json::object>();
    expect(paths.size()==1 && paths.contains("/public"),"only public paths");
    expect(cx::json::stringify(openapi_document(app,info))==cx::json::stringify(*parsed),
           "command document and mounted JSON share visible routes");

    request.target="/hidden";
    expect(app.dispatch(request).status==200,"hidden route still dispatches");
    App invalid;
    options.openapi_path="//external.example/api";
    expect(!mount_docs(invalid,info,options),"external link rejected");
    expect(invalid.routes().empty(),"invalid document registration leaves routes unchanged");
}

} // namespace

int main() {
    test_render();
    test_mount();
    test_public_schema_and_custom_paths();
}
