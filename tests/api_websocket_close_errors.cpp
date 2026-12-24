// SPDX-License-Identifier: Apache-2.0
#include <cx/api/websocket.hpp>
#include <cx/http/codec.hpp>
#include <cx/net/tcp.hpp>
#include <array>
#include <chrono>
#include <cstdlib>
#include <span>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {
template<class T> void require(const T& value) {
    if (!static_cast<bool>(value)) std::abort();
}

void write_all(cx::net::TcpStream& socket, cx::Bytes data) {
    while (!data.empty()) {
        auto count = socket.write_some(data);
        require(count && *count && *count <= data.size());
        data = data.subspan(*count);
    }
}

enum class Case { unmasked, invalid_utf8, oversized, handler_exception };

void run_case(Case test, std::uint16_t expected_code) {
    using namespace cx;
    using namespace cx::api;
    using namespace std::chrono_literals;
    App app;
    RouteSpec route;
    route.path = "/socket";
    route.operation_id = "socket";
    http::WebSocketLimits limits;
    if (test == Case::oversized) {
        limits.max_frame_bytes = 8;
        limits.max_message_bytes = 8;
    }
    bool reached = false;
    require(add_websocket_route(app, std::move(route),
        [&](const RequestContext&, http::WebSocketSession& ws) -> Result<void, http::ExchangeError> {
            reached = true;
            if (test == Case::handler_exception) throw std::runtime_error("handler failure");
            auto event = ws.receive();
            require(!event);
            require(ws.close_sent());
            return std::unexpected(event.error());
        }, {}, limits));

    auto listener = net::listen(net::Endpoint::from_ipv4(
        {std::byte{127}, std::byte{}, std::byte{}, std::byte{1}}, 0));
    require(listener);
    auto address = listener->local_endpoint(); require(address);
    auto client = net::connect(*address); require(client);
    auto accepted = listener->accept(); require(accepted);
    http::ServerOptions options;
    options.read_timeout = options.write_timeout = 3s;
    require(client->set_read_timeout(options.read_timeout));
    require(client->set_write_timeout(options.write_timeout));
    Result<void, http::ExchangeError> served;
    auto handler = app.handler();
    std::thread server([&] {
        served = http::serve_connection(std::move(*accepted), handler, options);
    });

    constexpr std::string_view handshake =
        "GET /socket HTTP/1.1\r\nHost: localhost\r\nUpgrade: websocket\r\n"
        "Connection: Upgrade\r\nSec-WebSocket-Version: 13\r\n"
        "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n\r\n";
    write_all(*client, std::as_bytes(std::span(handshake.data(), handshake.size())));
    if (test == Case::unmasked) {
        const std::array<std::byte, 3> frame{std::byte{0x81}, std::byte{1}, std::byte{'x'}};
        write_all(*client, frame);
    } else if (test == Case::invalid_utf8) {
        // A masked text frame whose decoded payload is the invalid byte FF.
        const std::array<std::byte, 7> frame{
            std::byte{0x81}, std::byte{0x81}, std::byte{1}, std::byte{2},
            std::byte{3}, std::byte{4}, std::byte{0xFE}};
        write_all(*client, frame);
    } else if (test == Case::oversized) {
        const std::array<std::byte, 9> payload{};
        auto frame = http::websocket_encode_frame(http::WebSocketEndpoint::client,
            http::WebSocketOpcode::binary, true, payload, {{1, 2, 3, 4}});
        require(frame); write_all(*client, *frame);
    }

    std::vector<std::byte> wire;
    for (;;) {
        std::array<std::byte, 512> buffer{};
        auto read = client->read_some(buffer); require(read);
        wire.insert(wire.end(), buffer.begin(), buffer.begin() + read->count);
        if (read->eof) break;
    }
    server.join();
    require(reached);
    require(!served); // serve_connection returns the typed ExchangeError.
    const auto expected_error = test == Case::handler_exception ? http::ExchangeErrorCode::handler
        : test == Case::oversized ? http::ExchangeErrorCode::limit : http::ExchangeErrorCode::body;
    require(served.error().code == expected_error);
    auto head = http::parse_response_head(wire);
    require(head && head->has_value());
    require((*head)->status == 101);
    require((*head)->headers.first("Upgrade") == "websocket");
    // Decode the entire post-upgrade stream, including EOF, to detect trailing
    // frames or an incorrectly appended HTTP error response.
    auto body = Bytes(wire).subspan((*head)->consumed);
    http::WebSocketDecoder decoder(http::WebSocketEndpoint::client);
    auto decoded = decoder.feed(body, true);
    require(decoded && decoded->complete);
    require(decoded->consumed == body.size());
    require(decoded->events.size() == 1);
    require(decoded->events[0].kind == http::WebSocketEventKind::close);
    require(decoded->events[0].close_code == expected_code);
    // A close frame from the server is unmasked. Check the exact wire length
    // as well, since a decoder may stop at the first close.
    require(body.size() >= 4);
    require(body[0] == std::byte{0x88});
    auto payload_size = std::to_integer<unsigned>(body[1]);
    require(payload_size >= 2 && payload_size <= 125);
    require(body.size() == payload_size + 2);
}
}

int main() {
    run_case(Case::unmasked, 1002);
    run_case(Case::invalid_utf8, 1007);
    run_case(Case::oversized, 1009);
    run_case(Case::handler_exception, 1011);
}
