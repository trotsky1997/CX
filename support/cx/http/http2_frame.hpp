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

// A bounded, owning representation of one HTTP/2 frame. Payload bytes are
// retained for all frame types, including types unknown to this implementation.
struct Http2Frame {
    std::uint8_t type = 0;
    std::uint8_t flags = 0;
    // RFC 7540 reserves the high stream-id bit. It is exposed separately and
    // is always zero for a frame accepted by the decoder or encoder.
    std::uint32_t stream_id = 0;
    std::vector<std::byte> payload;
};

enum class Http2FrameErrorCode {
    payload_too_large,
    stream_id_out_of_range,
    invalid_frame_size,
    invalid_stream_id,
    invalid_padding,
    invalid_priority,
    invalid_settings,
    invalid_ping,
    invalid_rst_stream,
    invalid_goaway,
    invalid_window_update,
    truncated_frame,
    invalid_preface,
    already_failed,
    already_complete
};

struct Http2FrameError {
    Http2FrameErrorCode code;
    std::size_t byte_offset = 0;
};

struct Http2FrameOptions {
    // The protocol maximum is 2^24-1. A smaller local limit can be selected.
    std::size_t max_payload_bytes = 16u * 1024u * 1024u;
};

// Encodes a single frame, including its nine-byte wire header.
Result<std::vector<std::byte>, Http2FrameError>
encode_http2_frame(const Http2Frame&, Http2FrameOptions = {});

// Parses an exact frame. Additional bytes are rejected; use Http2FrameDecoder
// for concatenated or incrementally received messages.
Result<Http2Frame, Http2FrameError>
decode_http2_frame(Bytes, Http2FrameOptions = {});

struct Http2FrameStep {
    std::size_t consumed = 0;
    std::size_t produced = 0;
};

// Incremental decoder for a sequence of frames. feed() consumes as many bytes
// as possible, stores at most one bounded frame plus pending complete frames,
// and reports partial input as success. take_frame() removes the oldest frame.
class Http2FrameDecoder {
public:
    explicit Http2FrameDecoder(Http2FrameOptions = {});
    Result<Http2FrameStep, Http2FrameError> feed(Bytes, bool eof = false);
    Result<Http2Frame, Http2FrameError> take_frame();
    bool has_frame() const noexcept;
    void reset() noexcept;
private:
    Http2FrameOptions options_;
    std::vector<std::byte> pending_;
    std::vector<Http2Frame> ready_;
    bool failed_ = false;
};

inline constexpr char http2_client_preface[] = "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n";

// Separate incremental parser for the 24-byte connection preface.
class Http2ClientPrefaceDecoder {
public:
    Result<bool, Http2FrameError> feed(Bytes, bool eof = false);
    void reset() noexcept;
private:
    std::size_t matched_ = 0;
    bool complete_ = false;
    bool failed_ = false;
};

} // namespace cx::http
