// SPDX-License-Identifier: Apache-2.0
#pragma once
#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/http/exchange.hpp>
#include <cx/http/websocket.hpp>
#include <cx/http/websocket_handshake.hpp>
#include <deque>
#include <string_view>
#endif

namespace cx::http {
class WebSocketSession {
public:
    WebSocketSession(net::TcpStream& stream, WebSocketLimits limits,
                    std::vector<std::byte> initial, bool eof,
                    std::size_t read_size, std::stop_token stop, std::string subprotocol = {});
    WebSocketSession(ServerTransport stream, WebSocketLimits limits,
                    std::vector<std::byte> initial, bool eof,
                    std::size_t read_size, std::stop_token stop, std::string subprotocol = {});
    WebSocketSession(const WebSocketSession&) = delete;
    WebSocketSession& operator=(const WebSocketSession&) = delete;
    Result<WebSocketEvent, ExchangeError> receive();
    Result<void, ExchangeError> send_text(std::string_view);
    Result<void, ExchangeError> send_binary(Bytes);
    Result<void, ExchangeError> ping(Bytes = {});
    Result<void, ExchangeError> close(std::uint16_t code = 1000, std::string_view reason = {});
    // Wait using the connection's read timeout until the peer returns its close frame.
    Result<void, ExchangeError> close_and_wait(std::uint16_t code = 1000, std::string_view reason = {});
    std::string_view subprotocol() const noexcept { return subprotocol_; }
    bool close_sent() const noexcept { return close_sent_; }
    bool close_received() const noexcept { return close_received_; }
    std::stop_token cancellation() const noexcept { return stop_; }
private:
    ServerTransport stream_;
    WebSocketLimits limits_;
    WebSocketDecoder decoder_;
    std::vector<std::byte> initial_;
    std::vector<std::byte> read_buffer_;
    std::deque<WebSocketEvent> events_;
    std::stop_token stop_;
    std::string subprotocol_;
    bool eof_ = false;
    bool close_sent_ = false, close_received_ = false;
    std::size_t sent_frames_ = 0;
    Result<void, ExchangeError> send_frame(WebSocketOpcode, Bytes);
    Result<void, ExchangeError> send_message(WebSocketOpcode, Bytes);
    Result<void, ExchangeError> write(Bytes);
};
using WebSocketHandler = std::function<Result<void,ExchangeError>(WebSocketSession&)>;
struct WebSocketUpgrade {
    WebSocketLimits limits{};
    WebSocketHandler handler;
};
Response websocket_response(const Request&, WebSocketHandler,
    const WebSocketHandshakeOptions& handshake = {}, WebSocketLimits limits = {});
} // namespace cx::http
