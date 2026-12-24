// SPDX-License-Identifier: Apache-2.0
#include <cx/http/websocket.hpp>

#include <algorithm>
#include <limits>

namespace cx::http {
namespace {
unsigned byte_value(std::byte b) { return std::to_integer<unsigned char>(b); }
std::byte as_byte(unsigned v) { return static_cast<std::byte>(v & 0xffu); }
bool valid_utf8(Bytes b) { return detail::find_first_invalid_utf8_bytes(b) == b.size(); }
bool valid_close_code(unsigned c) {
    if (c < 1000 || c >= 5000) return false;
    if (c == 1004 || c == 1005 || c == 1006 || c == 1015) return false;
    return !(c >= 1016 && c <= 2999);
}
bool control(WebSocketOpcode op) { return static_cast<unsigned>(op) >= 8; }
}

WebSocketDecoder::WebSocketDecoder(WebSocketEndpoint endpoint, WebSocketLimits limits)
    : endpoint_(endpoint), limits_(limits) {}

bool WebSocketDecoder::complete() const noexcept { return complete_; }

Result<WebSocketStep, WebSocketError> WebSocketDecoder::feed(Bytes input, bool eof) {
    if (failed_) return std::unexpected(WebSocketError{WebSocketErrorCode::already_failed});
    if (complete_) {
        if (!input.empty()) return std::unexpected(WebSocketError{WebSocketErrorCode::bytes_after_close});
        return WebSocketStep{0, true, {}};
    }
    WebSocketStep out;
    out.consumed = input.size();
    if (!input.empty()) pending_.insert(pending_.end(), input.begin(), input.end());
    auto fail = [&](WebSocketErrorCode code) -> Result<WebSocketStep, WebSocketError> {
        failed_ = true; return std::unexpected(WebSocketError{code});
    };
    std::size_t pos = 0;
    while (pending_.size() - pos >= 2) {
        const unsigned b0 = byte_value(pending_[pos]);
        const unsigned b1 = byte_value(pending_[pos + 1]);
        const bool fin = (b0 & 0x80u) != 0;
        if ((b0 & 0x70u) != 0) return fail(WebSocketErrorCode::invalid_reserved_bits);
        const unsigned opv = b0 & 0x0fu;
        if (!(opv == 0 || opv == 1 || opv == 2 || opv == 8 || opv == 9 || opv == 10))
            return fail(WebSocketErrorCode::invalid_opcode);
        const auto opcode = static_cast<WebSocketOpcode>(opv);
        const bool masked = (b1 & 0x80u) != 0;
        const bool must_mask = endpoint_ == WebSocketEndpoint::server;
        if (masked != must_mask) return fail(WebSocketErrorCode::invalid_mask);
        std::uint64_t len = b1 & 0x7fu;
        std::size_t head = 2;
        if (len == 126) {
            if (pending_.size() - pos < 4) break;
            len = (std::uint64_t(byte_value(pending_[pos + 2])) << 8) | byte_value(pending_[pos + 3]);
            if (len < 126) return fail(WebSocketErrorCode::noncanonical_length);
            head = 4;
        } else if (len == 127) {
            if (pending_.size() - pos < 10) break;
            if (byte_value(pending_[pos + 2]) & 0x80u) return fail(WebSocketErrorCode::length_overflow);
            len = 0;
            for (std::size_t i = 2; i < 10; ++i) len = (len << 8) | byte_value(pending_[pos + i]);
            if (len <= 65535) return fail(WebSocketErrorCode::noncanonical_length);
            head = 10;
        }
        if (control(opcode) && (!fin || len > 125))
            return fail(!fin ? WebSocketErrorCode::control_fragmented : WebSocketErrorCode::control_too_large);
        if (len > limits_.max_frame_bytes || len > std::numeric_limits<std::size_t>::max())
            return fail(WebSocketErrorCode::message_limit);
        std::size_t mask_at = pos + head;
        if (masked) head += 4;
        const std::size_t n = static_cast<std::size_t>(len);
        if (pending_.size() - pos < head || pending_.size() - pos - head < n) break;
        if (++frames_ > limits_.max_frames) return fail(WebSocketErrorCode::frame_limit);
        std::vector<std::byte> payload(n);
        const std::size_t data_at = pos + head;
        for (std::size_t i = 0; i < n; ++i) {
            unsigned v = byte_value(pending_[data_at + i]);
            if (masked) v ^= byte_value(pending_[mask_at + (i & 3u)]);
            payload[i] = as_byte(v);
        }
        pos = data_at + n;
        if (control(opcode)) {
            WebSocketEvent ev; ev.payload = std::move(payload);
            if (opcode == WebSocketOpcode::ping) ev.kind = WebSocketEventKind::ping;
            else if (opcode == WebSocketOpcode::pong) ev.kind = WebSocketEventKind::pong;
            else {
                ev.kind = WebSocketEventKind::close;
                if (ev.payload.size() == 1) return fail(WebSocketErrorCode::invalid_close_payload);
                if (ev.payload.size() >= 2) {
                    ev.close_code = static_cast<std::uint16_t>((byte_value(ev.payload[0]) << 8) | byte_value(ev.payload[1]));
                    if (!valid_close_code(ev.close_code)) return fail(WebSocketErrorCode::invalid_close_code);
                    Bytes reason(ev.payload.data() + 2, ev.payload.size() - 2);
                    if (!valid_utf8(reason)) return fail(WebSocketErrorCode::invalid_utf8);
                    for (std::size_t i = 2; i < ev.payload.size(); ++i) ev.close_reason.push_back(static_cast<char>(byte_value(ev.payload[i])));
                }
                complete_ = true;
            }
            out.events.push_back(std::move(ev));
            if (complete_ && pos != pending_.size()) return fail(WebSocketErrorCode::bytes_after_close);
            if (complete_) break;
            continue;
        }
        if (opcode == WebSocketOpcode::continuation) {
            if (!fragmented_) return fail(WebSocketErrorCode::unexpected_continuation);
        } else {
            if (fragmented_) return fail(WebSocketErrorCode::missing_continuation);
            message_opcode_ = opcode;
        }
        if (payload.size() > limits_.max_message_bytes - std::min(message_.size(), limits_.max_message_bytes))
            return fail(WebSocketErrorCode::message_limit);
        message_.insert(message_.end(), payload.begin(), payload.end());
        if (!fin) { fragmented_ = true; continue; }
        fragmented_ = false;
        if (message_opcode_ == WebSocketOpcode::text && !valid_utf8(Bytes(message_.data(), message_.size())))
            return fail(WebSocketErrorCode::invalid_utf8);
        WebSocketEvent ev; ev.kind = message_opcode_ == WebSocketOpcode::text ? WebSocketEventKind::text : WebSocketEventKind::binary;
        ev.payload = std::move(message_); message_.clear(); out.events.push_back(std::move(ev));
        message_opcode_ = WebSocketOpcode::continuation;
    }
    if (pos) pending_.erase(pending_.begin(), pending_.begin() + static_cast<std::ptrdiff_t>(pos));
    out.complete = complete_;
    if (eof && !complete_) return fail(WebSocketErrorCode::unexpected_eof);
    return out;
}

Result<std::vector<std::byte>, WebSocketError> websocket_encode_frame(
    WebSocketEndpoint sender, WebSocketOpcode opcode, bool fin, Bytes payload, WebSocketMask mask) {
    const unsigned op = static_cast<unsigned>(opcode);
    if (!(op == 0 || op == 1 || op == 2 || op == 8 || op == 9 || op == 10))
        return std::unexpected(WebSocketError{WebSocketErrorCode::invalid_encoder_input});
    if (control(opcode) && (!fin || payload.size() > 125))
        return std::unexpected(WebSocketError{!fin ? WebSocketErrorCode::control_fragmented : WebSocketErrorCode::control_too_large});
    if (opcode == WebSocketOpcode::continuation || opcode == WebSocketOpcode::text) {
        if (opcode == WebSocketOpcode::continuation || fin) {
            if (opcode == WebSocketOpcode::text && !valid_utf8(payload))
                return std::unexpected(WebSocketError{WebSocketErrorCode::invalid_utf8});
        }
    }
    if (opcode == WebSocketOpcode::close) {
        if (payload.size() == 1) return std::unexpected(WebSocketError{WebSocketErrorCode::invalid_close_payload});
        if (payload.size() >= 2) {
            unsigned code = (byte_value(payload[0]) << 8) | byte_value(payload[1]);
            if (!valid_close_code(code)) return std::unexpected(WebSocketError{WebSocketErrorCode::invalid_close_code});
            if (!valid_utf8(Bytes(payload.data() + 2, payload.size() - 2)))
                return std::unexpected(WebSocketError{WebSocketErrorCode::invalid_utf8});
        }
    }
    const bool masked = sender == WebSocketEndpoint::client;
    std::vector<std::byte> out;
    out.reserve(14 + payload.size());
    out.push_back(as_byte((fin ? 0x80u : 0u) | op));
    const unsigned m = masked ? 0x80u : 0u;
    if (payload.size() < 126) out.push_back(as_byte(m | static_cast<unsigned>(payload.size())));
    else if (payload.size() <= 65535) {
        out.push_back(as_byte(m | 126u)); out.push_back(as_byte(payload.size() >> 8)); out.push_back(as_byte(payload.size()));
    } else {
        out.push_back(as_byte(m | 127u));
        const std::uint64_t n = payload.size();
        for (int shift = 56; shift >= 0; shift -= 8) out.push_back(as_byte(static_cast<unsigned>(n >> shift)));
    }
    if (masked) for (auto b : mask.bytes) out.push_back(as_byte(b));
    for (std::size_t i = 0; i < payload.size(); ++i) {
        unsigned v = byte_value(payload[i]);
        if (masked) v ^= mask.bytes[i & 3u];
        out.push_back(as_byte(v));
    }
    return out;
}

Result<std::vector<std::byte>, WebSocketError> websocket_encode_message(
    WebSocketEndpoint sender, WebSocketOpcode opcode, Bytes payload,
    std::size_t frame_payload_bytes, WebSocketMask mask) {
    if ((opcode != WebSocketOpcode::text && opcode != WebSocketOpcode::binary) || frame_payload_bytes == 0)
        return std::unexpected(WebSocketError{WebSocketErrorCode::invalid_encoder_input});
    if (opcode == WebSocketOpcode::text && !valid_utf8(payload))
        return std::unexpected(WebSocketError{WebSocketErrorCode::invalid_utf8});
    std::vector<std::byte> out;
    std::size_t offset = 0; bool first = true;
    do {
        const std::size_t n = std::min(frame_payload_bytes, payload.size() - offset);
        const bool fin = offset + n == payload.size();
        auto frame = websocket_encode_frame(sender, first ? opcode : WebSocketOpcode::continuation,
            fin, Bytes(payload.data() + offset, n), mask);
        if (!frame) return std::unexpected(frame.error());
        out.insert(out.end(), frame->begin(), frame->end());
        offset += n; first = false;
        for (unsigned i = 0; i < 4; ++i) {
            if (++mask.bytes[i] != 0) break;
        }
    } while (offset < payload.size() || first);
    return out;
}

} // namespace cx::http
