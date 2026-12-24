// SPDX-License-Identifier: Apache-2.0
#include <cx/api.hpp>
#include <cx/api/response_variants.hpp>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace {
using namespace cx::api;
using cx::http::Response;

template<class T> void require(const T& condition, std::string_view message) {
    if (!condition) throw std::runtime_error(std::string(message));
}
template<class T> concept can_borrow_app = requires(T&& app) {
    RouteGroup::create(std::forward<T>(app));
};
static_assert(can_borrow_app<App&>);
static_assert(!can_borrow_app<App>);

Response text(std::string_view value, unsigned status = 200) {
    Response response;
    response.status = status;
    for (char c : value) response.body.push_back(static_cast<std::byte>(c));
    return response;
}
std::string body(const Response& response) {
    std::string value;
    for (auto byte : response.body) value.push_back(static_cast<char>(std::to_integer<unsigned char>(byte)));
    return value;
}
RouteSpec route(std::string method, std::string path, std::string operation) {
    RouteSpec spec;
    spec.method = std::move(method);
    spec.path = std::move(path);
    spec.operation_id = std::move(operation);
    return spec;
}
RouteGroup make_group(App& app, RouteGroupOptions options = {}) {
    auto result = RouteGroup::create(app, std::move(options));
    require(result, "group configuration must be accepted");
    return std::move(*result);
}
Response send(const App& app, const TestRequest& request) {
    auto response = TestClient(app).send(request);
    require(response, "in-process request must complete");
    return std::move(response->response);
}
ParameterSpec parameter(std::string name, ParameterLocation location, bool required, std::string description = {}) {
    return {std::move(name), location, required, cx::json::object{{"type", "string"}}, std::move(description)};
}

void nested_registration_and_openapi() {
    App app;
    {
        RouteGroupOptions parent_options;
        parent_options.prefix = "/orgs/{org}";
        parent_options.operation_id_prefix = "orgs.";
        parent_options.tags = {"common", "common"};
        parent_options.parameters = {
            parameter("org", ParameterLocation::path, true, "Organization"),
            parameter("X-Tenant", ParameterLocation::header, true, "Parent tenant")};
        auto parent = make_group(app, parent_options);
        RouteGroupOptions child_options;
        child_options.prefix = "/items";
        child_options.operation_id_prefix = "items.";
        child_options.tags = {"items", "common"};
        child_options.parameters = {parameter("x-tenant", ParameterLocation::header, true, "Child tenant")};
        auto child = parent.group(std::move(child_options));
        require(child, "nested group must compose");
        auto spec = route("GET", "/{id}", "get");
        spec.tags = {"items", "detail", "detail"};
        spec.parameters = {parameter("id", ParameterLocation::path, true, "Item"),
            parameter("X-TENANT", ParameterLocation::header, false, "Route tenant")};
        spec.responses.push_back({200, "Item", {}});
        require(child->add(std::move(spec), [](const RequestContext& context) {
            require(context.path_param("org") == "acme" && context.path_param("id") == "42", "real App path binding must use the composed path");
            require(!context.header("X-Tenant"), "route's optional declaration replaces a required group default");
            return text("acme:42");
        }), "nested route must register into App");
    }
    // Both group values have died; App owns the final route and its metadata.
    const auto response = send(app, TestRequest("GET", "/orgs/acme/items/42"));
    require(response.status == 200 && body(response) == "acme:42", "registered handler outlives registration views");
    require(app.routes().size() == 1, "there is only one underlying App route");
    const auto& registered = app.routes().front();
    require(registered.path == "/orgs/{org}/items/{id}" && registered.operation_id == "orgs.items.get", "prefixes are actual App metadata");
    require(registered.tags == std::vector<std::string>{"common", "items", "detail"}, "tags inherit in stable unique order");
    require(registered.parameters.size() == 3 && registered.parameters[1].name == "X-TENANT" &&
        !registered.parameters[1].required && registered.parameters[1].description == "Route tenant", "header defaults override by case-insensitive name without duplicate declarations");
    const auto document = openapi_document(app, {"Grouped API", "1.0", {}});
    const auto& operation = document.at("paths").at("/orgs/{org}/items/{id}").at("get");
    require(operation.at("operationId").as<std::string>() == "orgs.items.get", "OpenAPI sees the same qualified operation ID");
    require(operation.at("tags").as<cx::json::array>().size() == 3, "OpenAPI receives inherited tags");
    const auto& parameters = operation.at("parameters").as<cx::json::array>();
    require(parameters.size() == 3 && parameters[1].at("in").as<std::string>() == "header" &&
        !parameters[1].at("required").as<bool>(), "OpenAPI receives final parameter defaults");
    require(!document.at("paths").as<cx::json::object>().contains("/{id}"), "unqualified paths are not registered separately");
}

void roots_and_child_lifetime() {
    App app;
    RouteGroupOptions root_options;
    root_options.prefix = "/";
    auto root = make_group(app, root_options);
    require(root.options().prefix.empty(), "root slash canonicalizes to an empty prefix");
    require(root.add(route("GET", "/", "root"), [](const RequestContext&) { return text("root"); }), "root route registration");
    std::optional<RouteGroup> child;
    {
        RouteGroupOptions options;
        options.prefix = "/api";
        options.operation_id_prefix = "api.";
        auto parent = make_group(app, std::move(options));
        RouteGroupOptions identity;
        identity.prefix = "/";
        auto result = parent.group(std::move(identity));
        require(result, "child slash keeps parent prefix");
        child.emplace(std::move(*result));
    }
    require(child->add(route("GET", "/", "index"), [](const RequestContext&) { return text("api"); }), "route slash maps to group root");
    require(child->add(route("GET", "/health", "health"), [](const RequestContext&) { return text("healthy"); }), "child view survives parent view");
    require(body(send(app, TestRequest("GET", "/"))) == "root", "root route dispatch");
    require(body(send(app, TestRequest("GET", "/api"))) == "api", "non-root group index has no trailing slash");
    require(body(send(app, TestRequest("GET", "/api/health"))) == "healthy", "nested registration reaches real dispatch");
    require(send(app, TestRequest("GET", "/api/")).status == 404, "group does not introduce implicit slash redirects");
}

void inherited_parameters_enforce_real_requests() {
    App app;
    RouteGroupOptions options;
    options.prefix = "/protected";
    options.parameters = {parameter("X-Project", ParameterLocation::header, true, "Shared required project")};
    auto group = make_group(app, std::move(options));
    unsigned calls = 0;
    require(group.add(route("GET", "/value", "value"), [&](const RequestContext& context) {
        ++calls;
        return text(*context.header("X-Project"));
    }), "required shared declaration registration");
    auto response = send(app, TestRequest("GET", "/protected/value"));
    require(response.status == 422 && calls == 0, "App enforces the inherited required header before the handler");
    response = send(app, TestRequest("GET", "/protected/value").header("x-project", "own-project"));
    require(response.status == 200 && body(response) == "own-project" && calls == 1, "normal RequestContext sees the inherited header");
}

void malformed_metadata_and_global_conflicts() {
    App app;
    for (const std::string prefix : {"api", "/api/", "/api//v1", "/api?x=1", "/api/../v1",
            "/api/{bad-name}", "/api/:id", "/api/{id}/{id}", "/api\\v1", "/api#v1"}) {
        RouteGroupOptions options;
        options.prefix = prefix;
        auto result = RouteGroup::create(app, std::move(options));
        require(!result && result.error().code == AppErrorCode::invalid_metadata, "invalid prefix must fail before registration");
    }
    RouteGroupOptions duplicate;
    duplicate.parameters = {parameter("X-Project", ParameterLocation::header, true), parameter("x-project", ParameterLocation::header, false)};
    require(!RouteGroup::create(app, duplicate), "same-layer header defaults cannot duplicate by casing");
    duplicate.parameters = {parameter("id", ParameterLocation::path, false)};
    require(!RouteGroup::create(app, duplicate), "a shared path declaration must be required");
    duplicate = {};
    duplicate.tags = {""};
    require(!RouteGroup::create(app, duplicate), "empty tag must be rejected");
    duplicate = {};
    duplicate.operation_id_prefix = "invalid\n";
    require(!RouteGroup::create(app, duplicate), "control bytes in metadata fail clearly");
    auto root = make_group(app);
    auto bad = route("GET", "/{missing}", "missing");
    require(!root.add(bad, [](const RequestContext&) { return text("no"); }), "unbound path placeholder must fail");
    bad = route("GET", "/value", "extra");
    bad.parameters = {parameter("id", ParameterLocation::path, true)};
    require(!root.add(bad, [](const RequestContext&) { return text("no"); }), "extraneous shared path declaration must fail");
    bad = route("GET", "/value", "duplicate");
    bad.parameters = {parameter("q", ParameterLocation::query, false), parameter("q", ParameterLocation::query, true)};
    require(!root.add(bad, [](const RequestContext&) { return text("no"); }), "same-layer route declarations must not silently override each other");
    require(app.routes().empty(), "configuration failures leave the App untouched");
    RouteGroupOptions parameter_prefix;
    parameter_prefix.prefix = "/{id}";
    auto parent = make_group(app, parameter_prefix);
    require(!parent.group(parameter_prefix), "nested prefixes cannot repeat a path capture name");

    RouteGroupOptions a_options;
    a_options.prefix = "/a";
    a_options.operation_id_prefix = "shared.";
    auto a = make_group(app, a_options);
    a_options.prefix = "/b";
    auto b = make_group(app, a_options);
    require(a.add(route("GET", "/one", "id"), [](const RequestContext&) { return text("one"); }), "first route");
    const auto duplicate_id = b.add(route("GET", "/two", "id"), [](const RequestContext&) { return text("two"); });
    require(!duplicate_id && duplicate_id.error().code == AppErrorCode::duplicate_operation, "operation ID conflicts are handled by the same App");
    const auto duplicate_path = a.add(route("GET", "/one", "another"), [](const RequestContext&) { return text("other"); });
    require(!duplicate_path && duplicate_path.error().code == AppErrorCode::route && duplicate_path.error().route_error &&
        duplicate_path.error().route_error->code == cx::http::RouteErrorCode::duplicate_route, "path conflicts are handled by the same CoreHTTP router");
    require(app.routes().size() == 1 && body(send(app, TestRequest("GET", "/a/one"))) == "one", "failed global registration keeps the original handler and metadata");
}

struct Message {
    std::string value;
    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&Message::value>("value"));
    }
};
void typed_form_parameter_and_multipart_helpers() {
    App app;
    RouteGroupOptions options;
    options.prefix = "/v1";
    options.operation_id_prefix = "v1.";
    options.tags = {"v1"};
    auto group = make_group(app, options);
    require(add_typed<Message, Message>(group, route("POST", "/json", "json"), [](Message input) { return input; }), "typed helper registers into the group");
    require(add_form<Message, Message>(group, route("POST", "/form", "form"), [](Message input) { return input; }), "form helper registers into the group");
    require(add_parameters<int, std::optional<int>>(group, route("GET", "/{id}", "number"),
        std::tuple{path<int>("id"), query<std::optional<int>>("scale")},
        [](int id, std::optional<int> scale) { return text(std::to_string(id * scale.value_or(1))); }), "parameter helper supports a group and existing explicit type arguments");
    require(add_multipart(group, route("POST", "/upload", "upload"), std::vector{multipart_text("title")},
        [](MultipartInput input) {
            auto title = input.field<std::string>("title");
            require(title, "real multipart field must decode");
            return text(*title, 201);
        }), "multipart helper registers into the group");

    TestRequest json_request("POST", "/v1/json");
    require(json_request.json(cx::json::object{{"value", "json value"}}), "JSON request encoding");
    auto response = send(app, json_request);
    auto parsed = cx::json::parse(body(response));
    require(response.status == 200 && parsed && parsed->at("value").as<std::string>() == "json value", "typed body traverses real grouped route");
    response = send(app, TestRequest("POST", "/v1/form").header("Content-Type", "application/x-www-form-urlencoded").bytes("value=form+value"));
    parsed = cx::json::parse(body(response));
    require(response.status == 200 && parsed && parsed->at("value").as<std::string>() == "form value", "form body traverses real grouped route");
    response = send(app, TestRequest("GET", "/v1/42").query("scale", "2"));
    require(response.status == 200 && body(response) == "84", "typed parameters bind the composed path");
    response = send(app, TestRequest("GET", "/v1/invalid"));
    require(response.status == 422, "typed parameter errors retain their ordinary status");
    response = send(app, TestRequest("POST", "/v1/upload")
        .header("Content-Type", "multipart/form-data; boundary=cx-route-group")
        .bytes("--cx-route-group\r\nContent-Disposition: form-data; name=\"title\"\r\n\r\ngrouped upload\r\n--cx-route-group--\r\n"));
    require(response.status == 201 && body(response) == "grouped upload", "real multipart decoder receives the grouped request");
    const auto document = openapi_document(app, {"Helpers", "1", {}});
    require(document.at("paths").at("/v1/json").at("post").at("operationId").as<std::string>() == "v1.json", "typed helper shares qualified metadata");
    require(document.at("paths").at("/v1/form").at("post").at("requestBody").at("content").as<cx::json::object>().contains("application/x-www-form-urlencoded"), "form metadata remains on the final path");
    require(document.at("paths").at("/v1/upload").at("post").at("requestBody").at("content").as<cx::json::object>().contains("multipart/form-data"), "multipart metadata remains on the final path");
}

void app_only_helpers_use_explicit_qualification() {
    App app;
    RouteGroupOptions options;
    options.prefix = "/tools";
    options.operation_id_prefix = "tools.";
    auto group = make_group(app, options);
    auto async_route = group.qualify(route("GET", "/async", "async"));
    require(async_route, "async route qualification");
    require(add_async(group.app(), std::move(*async_route),
        [](const RequestContext&, cx::async::EventLoop&, std::stop_token) -> cx::async::Task<Response> {
            co_return text("asynchronous");
        }), "normal async registration accepts the explicitly qualified spec");
    auto negotiated_route = group.qualify(route("GET", "/representation", "representation"));
    require(negotiated_route, "negotiated route qualification");
    std::vector<ResponseRepresentation> representations;
    representations.push_back({BodySpec{"text/plain", cx::json::object{{"type", "string"}}, true},
        [](const RequestContext&) { return text("plain"); }});
    representations.push_back({BodySpec{"application/json", cx::json::object{{"type", "object"}}, true},
        [](const RequestContext&) { return text("{\"kind\":\"json\"}"); }});
    require(add_negotiated(group.app(), std::move(*negotiated_route), std::move(representations)), "normal negotiated registration accepts the explicitly qualified spec");
    auto response = send(app, TestRequest("GET", "/tools/async"));
    require(response.status == 200 && body(response) == "asynchronous", "actual async handler runs at the final path");
    response = send(app, TestRequest("GET", "/tools/representation").header("Accept", "text/plain"));
    require(response.status == 200 && body(response) == "plain" && response.headers.first("Content-Type") == "text/plain", "content negotiation follows its normal handler path");
    response = send(app, TestRequest("GET", "/tools/representation").header("Accept", "application/json"));
    require(response.status == 200 && response.headers.first("Content-Type") == "application/json", "second representation is selected by the real negotiated handler");
    require(app.routes().size() == 2 && app.routes()[0].operation_id == "tools.async", "explicit qualification registers once into App");
}
} // namespace

int main() {
    nested_registration_and_openapi();
    roots_and_child_lifetime();
    inherited_parameters_enforce_real_requests();
    malformed_metadata_and_global_conflicts();
    typed_form_parameter_and_multipart_helpers();
    app_only_helpers_use_explicit_qualification();
}
