// SPDX-License-Identifier: Apache-2.0
#include <cx/api/cors.hpp>
#include <cx/api/test_client.hpp>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace cx::api;
using cx::http::Response;

template<class T> void require(const T& condition, std::string_view message) {
    if (!condition) throw std::runtime_error(std::string(message));
}
Response text_response(unsigned status = 200, std::string_view text = "route body") {
    Response response;
    response.status = status;
    response.reason = "Application response";
    for (char c : text) response.body.push_back(static_cast<std::byte>(c));
    return response;
}
std::string body(const Response& response) {
    std::string result;
    for (auto byte : response.body) result.push_back(static_cast<char>(std::to_integer<unsigned char>(byte)));
    return result;
}
void use(App& app, CorsOptions options = {}) {
    auto middleware = cors(std::move(options));
    require(middleware, "CORS configuration must be accepted");
    require(app.use(std::move(*middleware)), "CORS middleware must join App pipeline");
}
void route(App& app, std::string method, std::string path, Handler handler) {
    RouteSpec spec;
    spec.operation_id = method + path;
    spec.method = std::move(method);
    spec.path = std::move(path);
    require(app.add(std::move(spec), std::move(handler)), "route must be registered");
}
Response send(const TestClient& client, const TestRequest& request) {
    auto result = client.send(request);
    require(result, "in-process request must complete");
    return std::move(result->response);
}
void no_grant(const Response& response) {
    for (const auto& header : response.headers.entries())
        require(header.name.size() < 15 || !cx::http::detail::ascii_iequals(
            std::string_view(header.name).substr(0, 15), "Access-Control-"), "response must not carry a CORS grant");
}
CorsOptions policy() {
    CorsOptions options;
    options.allowed_origins = {"https://ui.example:8443"};
    options.allowed_methods = {"GET", "POST"};
    options.allowed_headers = {"X-Trace", "Authorization", "x-trace"};
    options.expose_headers = {"X-Trace", "X-TRACE"};
    options.resource_origin = "https://service.example";
    options.allow_credentials = true;
    options.max_age_seconds = 600;
    return options;
}
TestRequest preflight(std::string method = "POST", std::string origin = "https://ui.example:8443") {
    TestRequest request("OPTIONS", "/not-a-route");
    request.header("Origin", std::move(origin)).header("Access-Control-Request-Method", std::move(method));
    return request;
}

void defaults_do_not_authorize() {
    App app;
    use(app);
    int calls = 0;
    const auto handler = [&](const RequestContext&) {
        ++calls;
        auto response = text_response(201);
        require(response.headers.set("Access-Control-Allow-Origin", "*"), "handler header");
        require(response.headers.set("access-control-allow-credentials", "true"), "handler header");
        return response;
    };
    route(app, "GET", "/value", handler);
    route(app, "OPTIONS", "/value", handler);
    TestClient client(app);
    auto response = send(client, TestRequest("GET", "/value").header("Origin", "https://other.example"));
    require(response.status == 201 && body(response) == "route body" && calls == 1, "default ordinary request keeps application behavior");
    no_grant(response);
    require(response.headers.first("Vary") == "Origin", "no-grant response still varies by origin");
    response = send(client, preflight("GET"));
    require(response.status == 403 && calls == 1, "default preflight is rejected before routing");
    no_grant(response);
    require(response.headers.first("Vary") == "Origin, Access-Control-Request-Method, Access-Control-Request-Headers", "preflight varies by all decision fields");
    response = send(client, TestRequest("OPTIONS", "/value").header("Access-Control-Request-Method", "POST"));
    require(response.status == 201 && calls == 2, "OPTIONS without Origin remains an application request");
    no_grant(response);
    response = send(client, TestRequest("OPTIONS", "/value").header("Origin", "https://other.example"));
    require(response.status == 201 && calls == 3, "OPTIONS without requested method remains an application request");
    no_grant(response);
}

void ordinary_response_and_vary() {
    App app;
    use(app, policy());
    int calls = 0;
    route(app, "POST", "/value", [&](const RequestContext&) {
        ++calls;
        auto response = text_response(201, "created");
        require(response.headers.append("Vary", "Accept-Encoding, origin"), "vary header");
        require(response.headers.append("vary", "Accept-Language, ORIGIN"), "vary header");
        require(response.headers.set("X-Trace", "trace-42"), "application header");
        require(response.headers.set("Access-Control-Allow-Origin", "*"), "downstream grant");
        require(response.headers.set("Access-Control-Allow-Headers", "*"), "downstream preflight grant");
        return response;
    });
    TestClient client(app);
    auto response = send(client, TestRequest("POST", "/value").header("Origin", "https://ui.example:8443"));
    require(response.status == 201 && body(response) == "created" && calls == 1, "allowed request keeps status and body");
    require(response.headers.first("Access-Control-Allow-Origin") == "https://ui.example:8443", "only approved origin is emitted");
    require(response.headers.first("Access-Control-Allow-Credentials") == "true", "credential grant is exact true");
    require(response.headers.first("Access-Control-Expose-Headers") == "x-trace", "exposed names normalize and deduplicate");
    require(response.headers.first("X-Trace") == "trace-42", "application headers survive");
    require(response.headers.all("Vary").size() == 1 && response.headers.first("Vary") == "Accept-Encoding, origin, Accept-Language", "Vary lines merge without duplicates");
    require(!response.headers.first("Access-Control-Allow-Headers") && !response.headers.first("Access-Control-Allow-Methods") && !response.headers.first("Access-Control-Max-Age"), "ordinary response contains no preflight-only grants");
    response = send(client, TestRequest("GET", "/missing").header("Origin", "https://ui.example:8443"));
    require(response.status == 404 && response.headers.first("Access-Control-Allow-Origin") == "https://ui.example:8443", "routed error response gets the same CORS policy");
}

void actual_preflight() {
    App app;
    use(app, policy());
    int calls = 0;
    route(app, "OPTIONS", "/not-a-route", [&](const RequestContext&) { ++calls; return text_response(); });
    TestClient client(app);
    auto request = preflight();
    request.header("Access-Control-Request-Headers", "X-TRACE, authorization")
        .header("access-control-request-headers", "x-trace");
    auto response = send(client, request);
    require(response.status == 204 && response.body.empty() && calls == 0, "preflight is handled before the application OPTIONS route");
    require(response.headers.first("Access-Control-Allow-Origin") == "https://ui.example:8443", "preflight exact origin");
    require(response.headers.first("Access-Control-Allow-Methods") == "POST", "preflight grants its approved method");
    require(response.headers.first("Access-Control-Allow-Headers") == "x-trace, authorization", "all requested headers explicitly approved and deduplicated");
    require(response.headers.first("Access-Control-Allow-Credentials") == "true", "preflight advertises explicit credentials policy");
    require(response.headers.first("Access-Control-Max-Age") == "600", "explicit cache age is used");
    require(!response.headers.first("Access-Control-Expose-Headers"), "preflight does not expose ordinary response headers");
    for (auto denied : {preflight("DELETE"), preflight("post"), preflight("POST", "https://denied.example")}) {
        response = send(client, denied);
        require(response.status == 403 && calls == 0, "disallowed origin or method rejects preflight");
        no_grant(response);
    }
    request = preflight();
    request.header("Access-Control-Request-Headers", "X-Unlisted");
    response = send(client, request);
    require(response.status == 403 && calls == 0, "unlisted requested header rejects the complete preflight");
    no_grant(response);
    auto no_authorization = policy();
    no_authorization.allowed_headers = {"X-Trace"};
    App explicit_headers;
    use(explicit_headers, no_authorization);
    response = send(TestClient(explicit_headers), preflight().header("Access-Control-Request-Headers", "Authorization"));
    require(response.status == 403, "Authorization requires an explicit allowlist entry");
    no_grant(response);
}

void malformed_requests_do_not_reach_routes() {
    App app;
    use(app, policy());
    int calls = 0;
    route(app, "GET", "/value", [&](const RequestContext&) { ++calls; return text_response(); });
    TestClient client(app);
    std::vector<TestRequest> requests;
    requests.push_back(TestRequest("GET", "/value").header("Origin", "https://ui.example:8443/") );
    requests.push_back(TestRequest("GET", "/value").header("Origin", "https://ui.example:8443 https://other.example") );
    requests.push_back(TestRequest("GET", "/value").header("Origin", "https://ui.example:8443").header("origin", "https://ui.example:8443") );
    requests.push_back(preflight().header("Access-Control-Request-Method", "POST"));
    requests.push_back(preflight("POST, GET"));
    requests.push_back(preflight().header("Access-Control-Request-Headers", "X-Trace, bad name"));
    requests.push_back(preflight().header("Access-Control-Request-Headers", " , \t"));
    requests.push_back(preflight().header("Access-Control-Request-Headers", "*"));
    for (const auto& request : requests) {
        const auto response = send(client, request);
        require(response.status == 400 && calls == 0, "malformed CORS request must fail before a route is invoked");
        no_grant(response);
    }
}

void trusted_same_origin_and_forbidden_policy() {
    auto options = policy();
    options.rejected_requests = CorsRejection::forbidden;
    App app;
    use(app, options);
    int calls = 0;
    route(app, "PUT", "/value", [&](const RequestContext&) { ++calls; return text_response(202); });
    TestClient client(app);
    auto response = send(client, TestRequest("PUT", "/value").header("Origin", "https://SERVICE.example:443"));
    require(response.status == 202 && calls == 1, "trusted same-origin requests bypass cross-origin method restrictions");
    no_grant(response);
    response = send(client, TestRequest("PUT", "/value"));
    require(response.status == 202 && calls == 2, "requests without Origin keep normal routing");
    response = send(client, TestRequest("PUT", "/value").header("Origin", "https://ui.example:8443"));
    require(response.status == 403 && calls == 2, "explicit forbidden policy stops a disallowed ordinary method");
    no_grant(response);
    response = send(client, TestRequest("PUT", "/value").header("Origin", "https://denied.example").header("Host", "denied.example"));
    require(response.status == 403 && calls == 2, "untrusted Host does not establish same-origin status");
    no_grant(response);
}

void wildcard_null_and_normalized_origin() {
    App public_app;
    CorsOptions any;
    any.allow_any_origin = true;
    any.allowed_methods = {"GET"};
    use(public_app, any);
    route(public_app, "GET", "/value", [](const RequestContext&) { return text_response(); });
    auto response = send(TestClient(public_app), TestRequest("GET", "/value").header("Origin", "https://any.example"));
    require(response.headers.first("Access-Control-Allow-Origin") == "*" && !response.headers.first("Access-Control-Allow-Credentials"), "explicit any-origin mode remains non-credentialed");

    App exact_app;
    CorsOptions exact;
    exact.allowed_origins = {"HTTPS://UI.example:443", "http://[::1]:8080", "null"};
    exact.allowed_methods = {"GET", "GET"};
    use(exact_app, exact);
    route(exact_app, "GET", "/value", [](const RequestContext&) { return text_response(); });
    for (const std::string origin : {"https://ui.example", "http://[::1]:8080", "null"}) {
        response = send(TestClient(exact_app), TestRequest("GET", "/value").header("Origin", origin));
        require(response.headers.first("Access-Control-Allow-Origin") == origin, "explicit serialized origin is reflected after approval");
    }
    response = send(TestClient(exact_app), TestRequest("GET", "/value").header("Origin", "https://ui.example:444"));
    no_grant(response);
}

void response_constraints_and_streams() {
    App app;
    use(app, policy());
    route(app, "GET", "/wild-vary", [](const RequestContext&) {
        auto response = text_response();
        require(response.headers.set("Vary", "Accept-Encoding, *"), "vary header");
        return response;
    });
    route(app, "GET", "/invalid-vary", [](const RequestContext&) {
        auto response = text_response();
        require(response.headers.set("Vary", "Accept-Encoding, bad name"), "vary header");
        return response;
    });
    route(app, "GET", "/capacity", [](const RequestContext&) {
        auto response = text_response();
        response.headers = cx::http::Headers(cx::http::HeaderOptions{3, 65536});
        require(response.headers.set("Content-Type", "text/plain"), "application header");
        return response;
    });
    route(app, "GET", "/stream", [](const RequestContext&) {
        Response response;
        response.status = 206;
        response.reason = "Partial Content";
        response.stream = cx::http::ResponseStream::own([sent = false]() mutable -> cx::http::ChunkResult {
            if (std::exchange(sent, true)) return std::optional<std::vector<std::byte>>{};
            return std::optional<std::vector<std::byte>>{std::vector<std::byte>{std::byte{0x41}, std::byte{0x42}}};
        });
        return response;
    });
    TestClient client(app);
    auto response = send(client, TestRequest("GET", "/wild-vary").header("Origin", "https://ui.example:8443"));
    require(response.status == 200 && response.headers.first("Vary") == "*", "existing Vary wildcard remains unbounded");
    for (const std::string path : {"/invalid-vary", "/capacity"}) {
        response = send(client, TestRequest("GET", path).header("Origin", "https://ui.example:8443"));
        require(response.status == 500, "response policy failure returns an explicit error");
        no_grant(response);
    }
    response = send(client, TestRequest("GET", "/stream").header("Origin", "https://ui.example:8443"));
    require(response.status == 206 && body(response) == "AB", "CORS preserves the actual stream producer and application status");
    require(response.headers.first("Access-Control-Allow-Origin") == "https://ui.example:8443", "stream has approved response headers");
}

void configuration_errors() {
    CorsOptions options;
    options.allow_any_origin = options.allow_credentials = true;
    auto result = cors(options);
    require(!result && result.error().code == CorsErrorCode::invalid_configuration && result.error().field == "allow_credentials", "wildcard credentials must not be accepted");
    options = {};
    options.allowed_origins = {"https://ui.example/"};
    result = cors(options);
    require(!result && result.error().code == CorsErrorCode::invalid_origin && result.error().field == "allowed_origins[0]", "origin errors identify the configuration item");
    options.allowed_origins = {"*"};
    require(!cors(options), "wildcard must use its explicit non-credentialed option");
    options = {};
    options.resource_origin = "null";
    require(!cors(options), "opaque null origins do not establish trusted same-origin status");
    options = {};
    options.allowed_methods = {"POST", "*"};
    result = cors(options);
    require(!result && result.error().field == "allowed_methods[1]", "method names are explicit tokens");
    options = {};
    options.allowed_headers = {"X-Trace", "Injected\r\nValue"};
    result = cors(options);
    require(!result && result.error().code == CorsErrorCode::invalid_header && result.error().field == "allowed_headers[1]", "header names cannot inject fields");
    options = {};
    options.expose_headers = {"*"};
    require(!cors(options), "exposed names are explicit");
}
} // namespace

int main() {
    defaults_do_not_authorize();
    ordinary_response_and_vary();
    actual_preflight();
    malformed_requests_do_not_reach_routes();
    trusted_same_origin_and_forbidden_policy();
    wildcard_null_and_normalized_origin();
    response_constraints_and_streams();
    configuration_errors();
}
