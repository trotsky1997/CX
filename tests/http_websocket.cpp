// SPDX-License-Identifier: Apache-2.0
#include <cx/http/websocket.hpp>

#include <array>
#include <cassert>
#include <cstddef>
#include <vector>

using namespace cx::http;
using cx::Bytes;
namespace {
std::vector<std::byte> bytes(std::initializer_list<unsigned> values) {
    std::vector<std::byte> out;
    for (auto value : values) out.push_back(static_cast<std::byte>(value));
    return out;
}
}

int main() {
    // Unmasked server ping and client pong control frames.
    auto ping = bytes({0x89, 0x01, 0x78});
    WebSocketDecoder client(WebSocketEndpoint::client);
    auto p = client.feed(ping);
    assert(p && p->events.size() == 1 && p->events[0].kind == WebSocketEventKind::ping);
    auto pong = websocket_encode_frame(WebSocketEndpoint::client, WebSocketOpcode::pong, true,
        Bytes(ping.data() + 2, 1), WebSocketMask{{1, 2, 3, 4}});
    assert(pong && pong->size() == 7 && (*pong)[1] == std::byte{0x81});

    // Masked client text frame and fragmented binary reassembly.
    auto masked_text = bytes({0x81, 0x82, 1, 2, 3, 4, 0x68, 0x67}); // "hi"
    WebSocketDecoder server(WebSocketEndpoint::server);
    auto t = server.feed(masked_text);
    assert(t && t->events.size() == 1 && t->events[0].kind == WebSocketEventKind::text);
    auto fragments = bytes({0x02, 0x02, 0x01, 0x02, 0x80, 0x02, 0x03, 0x04});
    WebSocketDecoder binary_decoder(WebSocketEndpoint::client);
    auto b = binary_decoder.feed(fragments);
    assert(b && b->events.size() == 1 && b->events[0].payload == bytes({1, 2, 3, 4}));

    auto encoded = websocket_encode_message(WebSocketEndpoint::server, WebSocketOpcode::binary,
        Bytes(fragments.data() + 2, 4), 2);
    assert(encoded && encoded->size() == 8);

    // Partial input succeeds until EOF; malformed mask direction and noncanonical
    // extended lengths report protocol errors.
    WebSocketDecoder partial(WebSocketEndpoint::client);
    auto first = partial.feed(Bytes(ping.data(), 1));
    assert(first && first->events.empty());
    auto eof = partial.feed({}, true);
    assert(!eof && eof.error().code == WebSocketErrorCode::unexpected_eof);
    WebSocketDecoder bad_mask(WebSocketEndpoint::client);
    auto mask_error = bad_mask.feed(masked_text);
    assert(!mask_error && mask_error.error().code == WebSocketErrorCode::invalid_mask);
    auto noncanonical = bytes({0x82, 0x7e, 0x00, 0x01, 0x00});
    WebSocketDecoder bad_length(WebSocketEndpoint::client);
    auto length_error = bad_length.feed(noncanonical);
    assert(!length_error && length_error.error().code == WebSocketErrorCode::noncanonical_length);
    auto bad_text = bytes({0x81, 0x01, 0xff});
    WebSocketDecoder utf8(WebSocketEndpoint::client);
    auto utf8_error = utf8.feed(bad_text);
    assert(!utf8_error && utf8_error.error().code == WebSocketErrorCode::invalid_utf8);

    // An empty close has no status or reason.
    WebSocketDecoder empty_close(WebSocketEndpoint::client);
    auto empty = empty_close.feed(bytes({0x88, 0x00}));
    assert(empty && empty->events.size() == 1);
    assert(empty->events[0].kind == WebSocketEventKind::close);
    assert(empty->events[0].close_code == 0 && empty->events[0].close_reason.empty());

    // Standard and application close codes, including a UTF-8 reason.
    for (unsigned code : {1000u, 1001u, 1011u, 3000u, 4000u, 4999u}) {
        WebSocketDecoder decoder(WebSocketEndpoint::client);
        auto result = decoder.feed(bytes({0x88, 0x04, code >> 8, code & 0xff, 0xc3, 0xa9}));
        assert(result && result->events.size() == 1);
        const auto& event = result->events[0];
        assert(event.kind == WebSocketEventKind::close && event.close_code == code);
        assert(event.close_reason == "\xc3\xa9");
    }

    WebSocketDecoder short_close(WebSocketEndpoint::client);
    auto short_error = short_close.feed(bytes({0x88, 0x01, 0x00}));
    assert(!short_error && short_error.error().code == WebSocketErrorCode::invalid_close_payload);
    auto after_error = short_close.feed(bytes({0x88, 0x00}));
    assert(!after_error && after_error.error().code == WebSocketErrorCode::already_failed);

    for (unsigned code : {1000u + 4u, 1005u, 1006u, 1015u, 5000u}) {
        WebSocketDecoder decoder(WebSocketEndpoint::client);
        auto result = decoder.feed(bytes({0x88, 0x02, code >> 8, code & 0xff}));
        assert(!result && result.error().code == WebSocketErrorCode::invalid_close_code);
    }

    WebSocketDecoder bad_reason(WebSocketEndpoint::client);
    auto reason_error = bad_reason.feed(bytes({0x88, 0x04, 0x03, 0xe8, 0xc3, 0x28}));
    assert(!reason_error && reason_error.error().code == WebSocketErrorCode::invalid_utf8);
    auto failed = bad_reason.feed({});
    assert(!failed && failed.error().code == WebSocketErrorCode::already_failed);
}
