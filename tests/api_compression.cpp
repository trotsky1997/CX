// SPDX-License-Identifier: Apache-2.0
#include <cx/api/app.hpp>
#include <cx/api/compression.hpp>
#include <cx/api/test_client.hpp>

#include <cassert>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#if defined(CX_HTTP_HAS_ZLIB)

namespace {

[[nodiscard]] std::string body_text(const cx::http::Response& response) {
    std::string text;
    text.reserve(response.body.size());
    for (const std::byte value : response.body) {
        text.push_back(static_cast<char>(std::to_integer<unsigned char>(value)));
    }
    return text;
}

[[nodiscard]] bool header_is(const cx::http::Headers& headers,
                             std::string_view name,
                             std::string_view value) {
    if constexpr (requires { headers.begin(); headers.end(); headers.begin()->name; }) {
        for (const auto& entry : headers) {
            if (cx::api::compression_detail::header_name_is(entry.name, name) &&
                entry.value == value) {
                return true;
            }
        }
    } else if constexpr (requires { headers.get(name); }) {
        const auto got = headers.get(name);
        return got && *got == value;
    }
    return false;
}

[[nodiscard]] cx::api::App make_app() {
    cx::api::App app;
    auto added = app.add(
        cx::api::RouteSpec{.method = "GET", .path = "/payload"},
        [](const cx::api::RequestContext&) {
            cx::http::Response response;
            response.status = 200;
            const std::string payload(512, 'x');
            response.body.reserve(payload.size());
            for (const char ch : payload) {
                response.body.push_back(static_cast<std::byte>(static_cast<unsigned char>(ch)));
            }
            response.headers.set("Content-Type", "text/plain");
            response.headers.set("Content-Length", std::to_string(response.body.size()));
            return response;
        });
    assert(added);
    auto middleware = cx::api::compression_middleware();
    auto used = app.use(std::move(middleware));
    assert(used);
    return app;
}

} // namespace

int main() {
    cx::api::App app;
    auto added = app.add(
        cx::api::RouteSpec{.method = "GET", .path = "/payload"},
        [](const cx::api::RequestContext&) {
            cx::http::Response response;
            response.status = 200;
            const std::string payload(512, 'x');
            response.body.reserve(payload.size());
            for (const char ch : payload) {
                response.body.push_back(static_cast<std::byte>(static_cast<unsigned char>(ch)));
            }
            response.headers.set("Content-Type", "text/plain");
            response.headers.set("Content-Length", std::to_string(response.body.size()));
            return response;
        });
    assert(added);
    assert(app.use(cx::api::compression_middleware()));

    cx::api::TestClient client(app);
    cx::api::TestRequest request{"GET", "/payload"};
    request.header("Accept-Encoding", "gzip");
    auto sent = client.send(request);
    assert(sent);
    assert(header_is(sent->response.headers, "Content-Encoding", "gzip"));
    assert(header_is(sent->response.headers, "Vary", "Accept-Encoding"));
    assert(sent->response.body.size() < 512);
    assert(body_text(sent->response).size() == sent->response.body.size());

    cx::api::TestRequest identity_request{"GET", "/payload"};
    identity_request.header("Accept-Encoding", "identity");
    auto identity = client.send(identity_request);
    assert(identity);
    assert(!cx::api::compression_detail::has_header(
        identity->response.headers, "Content-Encoding"));
    assert(body_text(identity->response) == std::string(512, 'x'));

    return 0;
}

#endif
