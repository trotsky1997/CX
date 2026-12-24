// SPDX-License-Identifier: Apache-2.0

#include <cx/http/websocket_handshake.hpp>

#include <cstdlib>
#include <optional>
#include <string_view>
#include <variant>

namespace {

void require(bool condition) {
    if (!condition) std::abort();
}

void set_header(cx::http::Request& request, std::string_view name, std::string_view value) {
    const auto result = request.headers.set(name, value);
    require(static_cast<bool>(result));
}

void append_header(cx::http::Request& request, std::string_view name, std::string_view value) {
    const auto result = request.headers.append(name, value);
    require(static_cast<bool>(result));
}

cx::http::Request example_request() {
    cx::http::Request request;
    request.target = "/local-socket";
    set_header(request, "Host", "localhost");
    set_header(request, "Upgrade", "websocket");
    set_header(request, "Connection", "Upgrade");
    set_header(request, "Sec-WebSocket-Version", "13");
    set_header(request, "Sec-WebSocket-Key", "dGhlIHNhbXBsZSBub25jZQ==");
    return request;
}

void expect_error(const cx::http::WebSocketHandshakeResult& result,
                  cx::http::WebSocketHandshakeErrorCode code, unsigned status) {
    const auto* error = std::get_if<cx::http::WebSocketHandshakeError>(&result);
    require(error != nullptr);
    require(error->code == code);
    require(error->status == status);
    require(error->response.status == status);
    if (status == 426) {
        const auto version = error->response.headers.first("Sec-WebSocket-Version");
        require(version && *version == "13");
    }
}

void expect_bad(const cx::http::Request& request,
                const cx::http::WebSocketHandshakeOptions& options = {}) {
    expect_error(cx::http::websocket_handshake(request, options),
                 cx::http::WebSocketHandshakeErrorCode::bad_request, 400);
}

void standard_example() {
    auto request = example_request();
    set_header(request, "Upgrade", "WebSocket");
    set_header(request, "Connection", "keep-alive, UpGrAdE");
    auto result = cx::http::websocket_handshake(request);
    const auto* response = std::get_if<cx::http::Response>(&result);
    require(response != nullptr);
    require(response->status == 101 && response->version == "HTTP/1.1");
    require(response->reason == "Switching Protocols");
    require(response->body.empty() && !response->stream);
    const auto accept = response->headers.first("Sec-WebSocket-Accept");
    require(accept && *accept == "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=");
    const auto upgrade = response->headers.first("Upgrade");
    const auto connection = response->headers.first("Connection");
    require(upgrade && *upgrade == "websocket");
    require(connection && *connection == "Upgrade");
    require(!response->headers.first("Sec-WebSocket-Protocol"));
}

void invalid_requests() {
    {
        auto r = example_request();
        r.method = "POST";
        expect_bad(r);
    }
    {
        auto r = example_request();
        r.version = "HTTP/1.0";
        expect_bad(r);
    }
    {
        auto r = example_request();
        r.body.push_back(std::byte{1});
        expect_bad(r);
    }
    {
        auto r = example_request();
        r.headers.erase("Host");
        expect_bad(r);
    }
    {
        auto r = example_request();
        r.headers.erase("Upgrade");
        expect_bad(r);
    }
    {
        auto r = example_request();
        set_header(r, "Upgrade", "websocket/other");
        expect_bad(r);
    }
    {
        auto r = example_request();
        set_header(r, "Connection", "keep-alive, x-upgrade");
        expect_bad(r);
    }
    {
        auto r = example_request();
        set_header(r, "Connection", "Upgrade, invalid token");
        expect_bad(r);
    }
    {
        auto r = example_request();
        r.headers.erase("Sec-WebSocket-Version");
        expect_bad(r);
    }
    {
        auto r = example_request();
        set_header(r, "Sec-WebSocket-Version", "8");
        expect_error(cx::http::websocket_handshake(r),
                     cx::http::WebSocketHandshakeErrorCode::unsupported_version, 426);
    }
    {
        auto r = example_request();
        set_header(r, "Sec-WebSocket-Version", "13, 8");
        expect_bad(r);
    }
    {
        auto r = example_request();
        append_header(r, "Sec-WebSocket-Version", "13");
        expect_bad(r);
    }
    {
        auto r = example_request();
        r.headers.erase("Sec-WebSocket-Key");
        expect_bad(r);
    }
    {
        auto r = example_request();
        append_header(r, "Sec-WebSocket-Key", "dGhlIHNhbXBsZSBub25jZQ==");
        expect_bad(r);
    }
    for (const auto key : {"", "YWJj", "dGhlIHNhbXBsZSBub25jZQ=",
                           "dGhlIHNhbXBsZSBub25jZQ=+", "dGhlIHNhbXBsZSBub25jZR==",
                           "dGhlIHNhbXBsZSBub25jZ!==", "AAAAAAAAAAAAAAAAAAAAAAAA"}) {
        auto r = example_request();
        set_header(r, "Sec-WebSocket-Key", key);
        expect_bad(r);
    }
}

void subprotocols() {
    auto request = example_request();
    set_header(request, "Sec-WebSocket-Protocol", "chat, binary.v1");
    append_header(request, "Sec-WebSocket-Protocol", "json.v2");
    cx::http::WebSocketHandshakeOptions options;
    options.supported_subprotocols = {"binary.v1", "json.v2"};
    options.selected_subprotocol = "json.v2";
    auto result = cx::http::websocket_handshake(request, options);
    const auto* response = std::get_if<cx::http::Response>(&result);
    require(response != nullptr);
    const auto selected = response->headers.first("Sec-WebSocket-Protocol");
    require(selected && *selected == "json.v2");
    options.selected_subprotocol = "chat";
    expect_bad(request, options);
    options.selected_subprotocol = "JSON.v2";
    expect_bad(request, options);
    options.supported_subprotocols.push_back("other");
    options.selected_subprotocol = "other";
    expect_bad(request, options);
    options.selected_subprotocol = "bad token";
    expect_bad(request, options);
    options.selected_subprotocol.reset();
    set_header(request, "Sec-WebSocket-Protocol", "chat, chat");
    request.headers.erase("Sec-WebSocket-Protocol");
    append_header(request, "Sec-WebSocket-Protocol", "chat, chat");
    expect_bad(request, options);
    request.headers.erase("Sec-WebSocket-Protocol");
    set_header(request, "Sec-WebSocket-Protocol", "bad token");
    expect_bad(request, options);
}

void origin_policy() {
    auto request = example_request();
    cx::http::WebSocketHandshakeOptions options;
    options.allow_origin = [](std::optional<std::string_view> origin) {
        return origin && *origin == "http://localhost";
    };
    expect_error(cx::http::websocket_handshake(request, options),
                 cx::http::WebSocketHandshakeErrorCode::forbidden_origin, 403);
    set_header(request, "Origin", "http://localhost");
    require(std::holds_alternative<cx::http::Response>(
        cx::http::websocket_handshake(request, options)));
    set_header(request, "Origin", "null");
    expect_error(cx::http::websocket_handshake(request, options),
                 cx::http::WebSocketHandshakeErrorCode::forbidden_origin, 403);
    append_header(request, "Origin", "http://localhost");
    expect_bad(request, options);
}

} // namespace

int main() {
    standard_example();
    invalid_requests();
    subprotocols();
    origin_policy();
}
