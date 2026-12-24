// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/core/prelude.hpp>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#endif

namespace cx::http {

enum class WebSocketEndpoint { client, server };
enum class WebSocketOpcode : std::uint8_t {
    continuation = 0x0, text = 0x1, binary = 0x2,
    close = 0x8, ping = 0x9, pong = 0xA
};
enum class WebSocketEventKind { text, binary, ping, pong, close };

struct WebSocketEvent {
    WebSocketEventKind kind = WebSocketEventKind::binary;
    std::vector<std::byte> payload;
    // Present for a valid close frame with a status code.
    std::uint16_t close_code = 0;
    std::string close_reason;
};

struct WebSocketLimits {
    std::size_t max_frame_bytes = 16u * 1024u * 1024u;
    std::size_t max_message_bytes = 16u * 1024u * 1024u;
    std::size_t max_frames = 65'536;
};

enum class WebSocketErrorCode {
    already_failed, already_complete, unexpected_eof, bytes_after_close,
    frame_limit, message_limit, invalid_opcode, invalid_reserved_bits,
    invalid_mask, noncanonical_length, length_overflow, control_fragmented,
    control_too_large, unexpected_continuation, missing_continuation,
    invalid_close_payload, invalid_close_code, invalid_utf8, invalid_encoder_input
};
struct WebSocketError { WebSocketErrorCode code; };
struct WebSocketStep {
    std::size_t consumed = 0;
    bool complete = false;
    std::vector<WebSocketEvent> events;
};

// Incremental RFC 6455 frame decoder. `endpoint` describes this decoder's
// local endpoint: servers require masked input and clients require unmasked input.
class WebSocketDecoder {
public:
    explicit WebSocketDecoder(WebSocketEndpoint endpoint, WebSocketLimits limits = {});
    Result<WebSocketStep, WebSocketError> feed(Bytes input, bool eof = false);
    bool complete() const noexcept;
private:
    WebSocketEndpoint endpoint_;
    WebSocketLimits limits_;
    std::vector<std::byte> pending_;
    std::vector<std::byte> message_;
    WebSocketOpcode message_opcode_ = WebSocketOpcode::continuation;
    std::size_t frames_ = 0;
    bool fragmented_ = false;
    bool complete_ = false;
    bool failed_ = false;
};

struct WebSocketMask { std::uint8_t bytes[4]{}; };

// Encodes one frame. Client endpoints must mask; server endpoints must not.
// Control frame constraints and opcode/fragmentation legality are enforced.
Result<std::vector<std::byte>, WebSocketError> websocket_encode_frame(
    WebSocketEndpoint sender, WebSocketOpcode opcode, bool fin, Bytes payload,
    WebSocketMask mask = {});

// Encodes one complete text or binary message, split into bounded frames.
// `frame_payload_bytes` must be positive. The mask is advanced deterministically
// between client frames by incrementing its four-byte key modulo 2^32.
Result<std::vector<std::byte>, WebSocketError> websocket_encode_message(
    WebSocketEndpoint sender, WebSocketOpcode opcode, Bytes payload,
    std::size_t frame_payload_bytes = 16u * 1024u,
    WebSocketMask mask = {});

} // namespace cx::http
