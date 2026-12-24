// SPDX-License-Identifier: Apache-2.0
#include <cx/api/conditional.hpp>
#include <cx/api/test_client.hpp>

#include <cassert>
#include <string>

namespace {

void conditional_routes() {
    cx::api::App app;
    std::string version = "v1";
    int reads = 0;
    int writes = 0;
    const auto provider = [&](const cx::api::RequestContext&) {
        return cx::http::EntityTag{version, false};
    };
    const auto read = [&](const cx::api::RequestContext&) {
        ++reads;
        cx::http::Response response{};
        response.status = 200;
        return response;
    };
    for (const auto* method : {"GET", "HEAD"}) {
        cx::api::RouteSpec spec;
        spec.method = method;
        spec.path = "/resource";
        spec.operation_id = std::string(method) + "Resource";
        auto result = cx::api::add_conditional_route(app, std::move(spec), provider, read);
        assert(result);
    }
    cx::api::RouteSpec write_spec;
    write_spec.method = "PUT";
    write_spec.path = "/resource";
    write_spec.operation_id = "updateResource";
    auto write_result = cx::api::add_conditional_route(app, std::move(write_spec), provider,
        [&](const cx::api::RequestContext&) {
            ++writes;
            version = "v2";
            cx::http::Response response{};
            response.status = 204;
            assert(response.headers.set("ETag", cx::api::entity_tag_value({version, false})));
            return response;
        });
    assert(write_result);

    cx::api::TestClient client(app);
    auto initial = client.send(cx::api::TestRequest("GET", "/resource"));
    assert(initial && initial->response.status == 200 && reads == 1);
    const auto has_tag = [](const cx::http::Response& response, const std::string& value) {
        for (const auto& header : response.headers.entries())
            if (header.name == "ETag" && header.value == value) return true;
        return false;
    };
    assert(has_tag(initial->response, "\"v1\""));
    for (const auto* method : {"GET", "HEAD"}) {
        auto result = client.send(cx::api::TestRequest(method, "/resource")
            .header("If-None-Match", "W/\"v1\""));
        assert(result && result->response.status == 304);
        assert(has_tag(result->response, "\"v1\""));
        assert(reads == 1);
    }
    auto malformed = client.send(cx::api::TestRequest("GET", "/resource")
        .header("If-None-Match", "unquoted"));
    assert(malformed && malformed->response.status == 400 && reads == 1);
    auto rejected = client.send(cx::api::TestRequest("PUT", "/resource")
        .header("If-Match", "W/\"v1\""));
    assert(rejected && rejected->response.status == 412 && writes == 0);
    assert(has_tag(rejected->response, "\"v1\""));
    auto duplicate = client.send(cx::api::TestRequest("PUT", "/resource")
        .header("If-None-Match", "*"));
    assert(duplicate && duplicate->response.status == 412 && writes == 0);
    auto updated = client.send(cx::api::TestRequest("PUT", "/resource")
        .header("If-Match", "\"v1\""));
    assert(updated && updated->response.status == 204 && writes == 1);
    assert(has_tag(updated->response, "\"v2\""));
    auto changed = client.send(cx::api::TestRequest("GET", "/resource")
        .header("If-None-Match", "\"v1\""));
    assert(changed && changed->response.status == 200 && reads == 2);
    assert(has_tag(changed->response, "\"v2\""));
    auto stale = client.send(cx::api::TestRequest("PUT", "/resource")
        .header("If-Match", "\"v1\""));
    assert(stale && stale->response.status == 412 && writes == 1);
}

} // namespace

int main() {
    conditional_routes();
}
