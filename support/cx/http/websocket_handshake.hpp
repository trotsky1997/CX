// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/http/exchange.hpp>
#endif

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace cx::http {

// Configure only on an explicitly registered local WebSocket endpoint.
struct WebSocketHandshakeOptions {
    // Subprotocol identifiers are case-sensitive HTTP tokens.
    std::vector<std::string> supported_subprotocols;
    // When set, this identifier must be both supported and offered.
    // An unset selection uses the selection policy below.
    std::optional<std::string> selected_subprotocol;
    // Called after the request has passed protocol checks. The argument is
    // nullopt when Origin is absent. Views are valid only during the call.
    // An empty policy permits any origin, including an absent Origin.
    std::function<bool(std::optional<std::string_view>)> allow_origin;
    // Use server preference when the caller does not choose an explicit subprotocol.
    bool select_first_supported = false;
};

enum class WebSocketHandshakeErrorCode {
    bad_request,
    unsupported_version,
    forbidden_origin,
};

struct WebSocketHandshakeError {
    WebSocketHandshakeErrorCode code = WebSocketHandshakeErrorCode::bad_request;
    unsigned status = 400;
    // Owned HTTP response. A 426 response advertises WebSocket version 13.
    Response response;
};

// Response owns all serialized handshake fields. Failure also owns an HTTP
// response suitable for returning through the local HTTP server.
using WebSocketHandshakeResult = std::variant<Response, WebSocketHandshakeError>;

// Evaluate an HTTP/1.1 server upgrade request. This helper performs no I/O,
// route registration, connection ownership transfer, or WebSocket framing.
[[nodiscard]] WebSocketHandshakeResult websocket_handshake(
    const Request& request, const WebSocketHandshakeOptions& options = {});

} // namespace cx::http
