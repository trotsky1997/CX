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

std::optional<std::string> protocol(const cx::http::WebSocketHandshakeResult& result) {
    const auto* response = std::get_if<cx::http::Response>(&result);
    require(response && response->status == 101);
    const auto header = response->headers.first("Sec-WebSocket-Protocol");
    if (header) return std::string(*header);
    return std::nullopt;
}
}

int main() {
    using namespace cx::http;
    Request request;
    request.target = "/chat";
    require(bool(request.headers.set("Host", "localhost")));
    require(bool(request.headers.set("Upgrade", "websocket")));
    require(bool(request.headers.set("Connection", "Upgrade")));
    require(bool(request.headers.set("Sec-WebSocket-Version", "13")));
    require(bool(request.headers.set("Sec-WebSocket-Key", "dGhlIHNhbXBsZSBub25jZQ==")));

    WebSocketHandshakeOptions options;
    options.supported_subprotocols = {"V2", "v2", "v1"};
    options.select_first_supported = true;
    require(!protocol(websocket_handshake(request, options)));
    require(bool(request.headers.append("Sec-WebSocket-Protocol", "unrelated")));
    require(!protocol(websocket_handshake(request, options)));
    require(bool(request.headers.append("Sec-WebSocket-Protocol", "v1, v2")));
    require(protocol(websocket_handshake(request, options)) == "v2");

    options.select_first_supported = false;
    require(!protocol(websocket_handshake(request, options)));

    options.select_first_supported = true;
    options.selected_subprotocol = "v1";
    require(protocol(websocket_handshake(request, options)) == "v1");
    options.selected_subprotocol = "V2";
    require(std::holds_alternative<WebSocketHandshakeError>(websocket_handshake(request, options)));
}
