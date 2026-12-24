// SPDX-License-Identifier: Apache-2.0
#include "../examples/cx-api-composed/application.hpp"
#include <algorithm>
#include <stdexcept>

namespace {
using namespace cx::api;
using cx_api_composed_example::route;
using cx_api_composed_example::text;

template<class T> void require(const T& condition, std::string_view message) {
    if (!static_cast<bool>(condition)) throw std::runtime_error(std::string(message));
}
std::string body_text(const cx::http::Response& response) {
    std::string value;
    for (auto byte : response.body) value.push_back(static_cast<char>(byte));
    return value;
}
TestResponse send(const App& app, TestRequest request) {
    auto result = TestClient(app).send(request);
    require(result, "TestClient request failed");
    return std::move(*result);
}
void composed_requests_and_schemas() {
    App app;
    require(cx_api_composed_example::configure(app), "composed registration");
    require(app.routes().size() == 5, "five real App routes");
    auto order = send(app, TestRequest("GET", "/v1/orders/open"));
    require(order.response.status == 200 && body_text(order.response) == "open:asc:brief",
        "absent optional enum values use handler defaults");
    auto chosen = send(app, TestRequest("GET", "/v1/orders/closed")
        .query("sort", "desc").header("X-View", "full"));
    require(chosen.response.status == 200 && body_text(chosen.response) == "closed:desc:full",
        "path, query and header enum binding");
    for (auto request : {
        TestRequest("GET", "/v1/orders/unknown"),
        TestRequest("GET", "/v1/orders/open").query("sort", "ASC"),
        TestRequest("GET", "/v1/orders/open").query("sort", ""),
        TestRequest("GET", "/v1/orders/open").query("sort", "asc").query("sort", "desc"),
        TestRequest("GET", "/v1/orders/open").header("X-View", "brief").header("x-view", "full")}) {
        auto invalid = send(app, std::move(request));
        require(invalid.response.status == 422, "invalid enum rejected through normal App");
    }

    auto valid = send(app, TestRequest("POST", "/v1/ranges")
        .header("Content-Type", "application/json").bytes(R"({"start":2,"end":5})"));
    require(valid.response.status == 201, "typed route status");
    auto decoded = TestClient::json(valid);
    require(decoded && decoded->as<cx::json::object>().at("length").integer() == 3,
        "typed output from nested route");
    auto invalid = send(app, TestRequest("POST", "/v1/ranges")
        .header("Content-Type", "application/json").bytes(R"({"start":-1,"end":-2})"));
    require(invalid.response.status == 422 && body_text(invalid.response).find("range_order") != std::string::npos,
        "cross-field issues use normal problem response");

    auto english = send(app, TestRequest("GET", "/v1/messages/greeting")
        .header("Accept-Language", "en"));
    require(body_text(english.response) == "Hello" &&
        english.response.headers.first("Content-Language") == "en-US", "language prefix selection");
    std::string vary;
    for (const auto value : english.response.headers.all("Vary")) vary += std::string(value);
    require(vary.find("Accept-Encoding") != std::string::npos &&
        vary.find("Accept-Language") != std::string::npos, "Vary merged with handler field");
    auto french = send(app, TestRequest("GET", "/v1/messages/greeting")
        .header("Accept-Language", "en;q=0, fr;q=0.7"));
    require(body_text(french.response) == "Bonjour" &&
        french.response.headers.first("Content-Language") == "fr", "quality selection");
    for (const auto& [header, status] : {std::pair{"de", 406u}, std::pair{"en;q=2", 400u}}) {
        auto rejected = send(app, TestRequest("GET", "/v1/messages/greeting").header("Accept-Language", header));
        require(rejected.response.status == status && rejected.response.headers.first("Vary"),
            "negotiation problem has Vary");
    }

    auto document = openapi_document(app.routes(), {"Composed", "1.0", {}});
    const auto& root = document.as<cx::json::object>();
    const auto& paths = root.at("paths").as<cx::json::object>();
    const auto& operation = paths.at("/v1/orders/{state}").as<cx::json::object>()
        .at("get").as<cx::json::object>();
    require(operation.at("operationId").as<std::string>() == "v1.order.list", "operation prefixes");
    const auto& tags = operation.at("tags").as<cx::json::array>();
    require(tags.size() == 2 && tags[0].as<std::string>() == "api" &&
        tags[1].as<std::string>() == "orders", "inherited tags");
    bool found_path = false, found_optional_query = false, found_header = false;
    for (const auto& item : operation.at("parameters").as<cx::json::array>()) {
        const auto& parameter = item.as<cx::json::object>();
        const auto& name = parameter.at("name").as<std::string>();
        if (name == "X-Tenant") { found_header = true; continue; }
        const auto& ref = parameter.at("schema").as<cx::json::object>().at("$ref").as<std::string>();
        const auto key = ref.substr(std::string_view("#/components/schemas/").size());
        const auto& schema = root.at("components").as<cx::json::object>()
            .at("schemas").as<cx::json::object>().at(key).as<cx::json::object>();
        require(schema.at("type").as<std::string>() == "string" &&
            schema.at("enum").as<cx::json::array>().size() == 2, "wire enum schema");
        if (name == "state") found_path = parameter.at("required").as<bool>();
        if (name == "sort") found_optional_query = !parameter.at("required").as<bool>();
    }
    require(found_path && found_optional_query && found_header, "runtime descriptors in OpenAPI");
}

void validation_is_before_business_handler() {
    using cx_api_composed_example::Range;
    using cx_api_composed_example::Created;
    App app;
    auto view = RouteGroup::create(app, {"/direct", "direct.", {}, {}});
    require(view, "borrowed registration view");
    int validations = 0, calls = 0;
    auto added = add_validated_typed<Range, Created>(*view, route("POST", "/range", "range"),
        [&](const Range& value, ModelIssues& issues) {
            ++validations;
            if (value.end < value.start) issues.push_back({"end", "order", "Invalid order"});
        }, [&](Range) { ++calls; return Created{1}; });
    require(added, "validated typed registration via RouteGroup");
    auto rejected = send(app, TestRequest("POST", "/direct/range")
        .header("Content-Type", "application/json").bytes(R"({"start":5,"end":2})"));
    require(rejected.response.status == 422 && validations == 1 && calls == 0, "skip handler on issues");
    auto malformed = send(app, TestRequest("POST", "/direct/range")
        .header("Content-Type", "application/json").bytes(R"({"start":"bad","end":2})"));
    require(malformed.response.status == 422 && validations == 1 && calls == 0,
        "decode failure skips validator and handler");
}

void cursor_pages_and_typed_errors() {
    App app;
    require(cx_api_composed_example::configure(app), "configure cursor and typed error routes");
    auto first = send(app, TestRequest("GET", "/v1/catalog"));
    auto first_json = TestClient::json(first);
    require(first.response.status == 200 && first_json, "cursor page JSON through TestClient");
    require(first_json->at("items").as<cx::json::array>().size() == 2 &&
        first_json->at("items").at(0).at("name").string() == "alpha" &&
        first_json->at("next_cursor").string() == "after-beta" &&
        first_json->at("request").at("limit").integer() == 2, "owning cursor response model");
    auto last = send(app, TestRequest("GET", "/v1/catalog").query("cursor", "after-beta"));
    auto last_json = TestClient::json(last);
    require(last.response.status == 200 && last_json &&
        last_json->at("items").as<cx::json::array>().size() == 1 &&
        last_json->at("items").at(0).at("name").string() == "gamma" &&
        !last_json->at("has_more").as<bool>(), "explicit opaque cursor selects next page");
    for (auto request : {TestRequest("GET", "/v1/catalog").query("limit", "0"),
        TestRequest("GET", "/v1/catalog").query("cursor", ""),
        TestRequest("GET", "/v1/catalog").query("cursor", "unknown")})
        require(send(app, std::move(request)).response.status == 422, "pagination errors use normal boundary");
    auto found = send(app, TestRequest("GET", "/v1/catalog/lookup").query("name", "beta"));
    auto found_json = TestClient::json(found);
    require(found.response.status == 200 && found_json && found_json->at("name").string() == "beta",
        "expected model success is serialized");
    auto missing = send(app, TestRequest("GET", "/v1/catalog/lookup").query("name", "other"));
    auto missing_json = TestClient::json(missing);
    require(missing.response.status == 404 && missing_json &&
        missing_json->at("title").string() == "Local item not found",
        "runtime error map retains metadata after temporary description dies");
    const auto found_spec = std::find_if(app.routes().begin(), app.routes().end(),
        [](const auto& candidate) { return candidate.operation_id == "v1.catalog.lookup"; });
    require(found_spec != app.routes().end(), "registered typed error operation");
    const auto& spec = *found_spec;
    bool success = false, problem = false;
    for (const auto& response : spec.responses) {
        success |= response.status == 200 && response.body && response.body->media_type == "application/json";
        problem |= response.status == 404 && response.body && response.body->media_type == "application/problem+json";
    }
    require(success && problem, "typed success and mapped error have OpenAPI response metadata");
}

void shared_path_contract_and_metadata_errors() {
    App app;
    auto spec = route("GET", "/items/{item}", "item");
    spec.parameters.push_back({"item", ParameterLocation::path, false,
        cx::json::object{{"type", "string"}}, {}});
    const auto original = spec;
    require(app.add(std::move(spec), [](const RequestContext& context) {
        return text(context.path_param("item").value_or("missing"));
    }), "path required normalization");
    require(app.routes().front().parameters.front().required, "registered path parameter required");
    require(body_text(send(app, TestRequest("GET", "/items/42")).response) == "42", "real path binding");
    auto raw_document = openapi_document(std::span<const RouteSpec>(&original, 1), {"Raw", "1", {}});
    const auto& parameter = raw_document.as<cx::json::object>().at("paths").as<cx::json::object>()
        .at("/items/{item}").as<cx::json::object>().at("get").as<cx::json::object>()
        .at("parameters").as<cx::json::array>().front().as<cx::json::object>();
    require(parameter.at("required").as<bool>(), "direct OpenAPI path normalization");
    auto bad = route("GET", "/bad/{missing}", "bad");
    auto failed = app.add(std::move(bad), [](const RequestContext&) { return text("wrong"); });
    require(!failed && failed.error().code == AppErrorCode::invalid_metadata && app.routes().size() == 1,
        "missing path metadata rejected before insertion");

    enum class Choice { one, two };
    RouteGroupComposition description;
    auto binding_error = add_enum_parameters(description, route("GET", "/bad", "badEnum"),
        std::tuple{enum_query<Choice>("choice", EnumMapping<Choice>{{"same", Choice::one}, {"same", Choice::two}})},
        [](Choice) { return text("wrong"); });
    require(!binding_error && binding_error.error().code == AppErrorCode::invalid_metadata,
        "invalid mapping rejected during description registration");
}
} // namespace

int main() {
    composed_requests_and_schemas();
    validation_is_before_business_handler();
    cursor_pages_and_typed_errors();
    shared_path_contract_and_metadata_errors();
}
