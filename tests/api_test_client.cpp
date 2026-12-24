// SPDX-License-Identifier: Apache-2.0
#include <cx/api/test_client.hpp>

#include <cassert>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace {
using namespace cx::api;

cx::http::Response text_response(std::string_view text) {
    cx::http::Response response;
    for (unsigned char c : text) response.body.push_back(static_cast<std::byte>(c));
    return response;
}

void test_json_and_request() {
    App app;
    RouteSpec route;
    route.method = "POST";
    route.path = "/echo/{id}";
    route.operation_id = "echo";
    route.parameters.push_back({"id", ParameterLocation::path, true, {}, "ID"});
    auto added = app.add(route, [](const RequestContext& ctx) {
        assert(ctx.path_param("id") == "42");
        assert(ctx.query_param("q") == "hello + world");
        assert(ctx.query().count("q") == 2);
        assert(ctx.header("Content-Type") == "application/json");
        assert(ctx.cookie("theme") == "dark");
        auto values = ctx.request().headers.all("X-Order");
        assert(values.size() == 2 && values[0] == "one" && values[1] == "two");
        auto response = text_response("");
        response.status = 201;
        response.reason = "Created";
        response.body = ctx.request().body;
        auto header = response.headers.append("Content-Type", "application/json");
        assert(header);
        return response;
    });
    assert(added);
    auto value = cx::json::parse("{\"count\":7,\"enabled\":true}");
    assert(value);
    TestRequest request("POST", "/echo/42");
    request.query("q", "hello + world").query("q", "second")
        .header("X-Order", "one").header("X-Order", "two").header("Cookie", "theme=dark");
    auto encoded = request.json(*value);
    assert(encoded);
    TestClient client(app);
    auto result = client.send(request);
    assert(result && result->response.status == 201);
    assert(result->response.reason == "Created");
    auto decoded = TestClient::json(*result);
    assert(decoded);
    assert(cx::json::stringify(*decoded) == cx::json::stringify(*value));

    TestRequest invalid("GET", "/");
    invalid.header("Bad\nName", "value");
    auto rejected = client.send(invalid);
    assert(!rejected && rejected.error().code == TestClientErrorCode::invalid_header);
    auto missing = client.send(TestRequest("GET", "/missing"));
    assert(missing && missing->response.status == 404);
}

void test_owned_stream() {
    App app;
    int alive = 0;
    struct Resource {
        int& count;
        explicit Resource(int& n) : count(n) { ++count; }
        ~Resource() { --count; }
    };
    auto registered = app.dependencies().scoped<Resource>([&](DependencyScope&)
        -> cx::Result<std::shared_ptr<Resource>, DependencyError> {
        return std::make_shared<Resource>(alive);
    });
    assert(registered);
    RouteSpec route;
    route.path = "/stream";
    route.operation_id = "stream";
    auto added = app.add(route, [](const RequestContext& ctx) {
        auto resource = ctx.dependency<Resource>();
        assert(resource);
        cx::http::Response response;
        response.status = 206;
        auto header = response.headers.append("X-Stream", "yes");
        assert(header);
        response.stream = cx::http::ResponseStream::own(
            [state = std::make_unique<int>(0), &ctx]() mutable -> cx::http::ChunkResult {
                assert(ctx.dependency<Resource>());
                assert(ctx.request().target == "/stream");
                if ((*state)++ == 2) return std::optional<std::vector<std::byte>>{};
                return std::optional<std::vector<std::byte>>{
                    std::vector<std::byte>{std::byte{0x41}}};
            });
        return response;
    });
    assert(added);
    TestClient client(app);
    auto result = client.send(TestRequest("GET", "/stream"));
    assert(result && result->response.status == 206);
    assert(result->response.headers.first("X-Stream") == "yes");
    assert(result->response.body.size() == 2 && !result->response.stream);
    assert(alive == 0);

    TestClient byte_limited(app, {1, 10});
    auto bytes = byte_limited.send(TestRequest("GET", "/stream"));
    assert(!bytes && bytes.error().code == TestClientErrorCode::byte_limit);
    assert(alive == 0);
    TestClient call_limited(app, {10, 2});
    auto calls = call_limited.send(TestRequest("GET", "/stream"));
    assert(!calls && calls.error().code == TestClientErrorCode::call_limit);
    assert(alive == 0);
}
} // namespace

int main() {
    test_json_and_request();
    test_owned_stream();
}
