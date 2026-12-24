// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/http/exchange.hpp>
#include <cx/http/http2_frame.hpp>
#include <cx/http/hpack.hpp>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <vector>

namespace cx::http {

enum class Http2ResponseErrorCode {
    invalid_stream_id,
    invalid_frame_size,
    invalid_status,
    invalid_header,
    unsupported_response,
    forbidden_body,
    producer_failed,
    response_limit,
    hpack
};

struct Http2ResponseError {
    Http2ResponseErrorCode code;
    std::optional<hpack::Error> compression_error{};
};

// Owns the buffered response and the encoded header block. Each successful
// next() transfers one frame to the caller and advances the cursor. Retain a
// transferred frame until it has been fully written to the transport.
class Http2ResponseSendPlan {
public:
    Http2ResponseSendPlan(const Http2ResponseSendPlan&) = delete;
    Http2ResponseSendPlan& operator=(const Http2ResponseSendPlan&) = delete;
    Http2ResponseSendPlan(Http2ResponseSendPlan&&) noexcept = default;
    Http2ResponseSendPlan& operator=(Http2ResponseSendPlan&&) noexcept = default;

    // Window values are the currently available connection and stream credit.
    // A nonpositive window blocks DATA and postpones starting an unmeasured
    // or nonempty producer. No frame means either blocked or
    // complete; use done() to distinguish them. Debit credit for DATA payload
    // bytes when accepting a frame for transmission.
    std::optional<Http2Frame> next(std::int64_t connection_window,
                                   std::int64_t stream_window);
    bool done() const noexcept;
    std::size_t header_bytes_sent() const noexcept { return header_offset_; }
    std::size_t body_bytes_sent() const noexcept { return body_sent_; }
    std::optional<Http2ResponseError> failure() const noexcept { return failure_; }
    void limit_frame_size(std::size_t size) noexcept { if(size) frame_size_=size; }

private:
    friend class Http2ResponseEncoder;
    Http2ResponseSendPlan(std::uint32_t stream_id, std::size_t frame_size,
                          hpack::Block headers, std::vector<std::byte> body,
                          std::optional<ResponseStream> stream, hpack::Block trailers,
                          std::size_t max_stream_bytes, bool declared_empty_stream);
    std::uint32_t stream_id_;
    std::size_t frame_size_;
    hpack::Block headers_;
    std::vector<std::byte> body_;
    std::size_t header_offset_ = 0;
    std::size_t body_offset_ = 0;
    bool headers_done_ = false;
    std::optional<ResponseStream> stream_;
    hpack::Block trailers_;
    std::size_t trailer_offset_=0, body_sent_=0, producer_calls_=0, max_stream_bytes_=0;
    bool stream_eof_=false, stream_finished_=false, declared_empty_stream_=false;
    std::optional<Http2ResponseError> failure_;
};

// One encoder per outbound HTTP/2 connection. Plans must be transmitted in
// creation order, with each HEADERS/CONTINUATION sequence contiguous. Do not
// discard an encoded plan and continue using this encoder on the connection.
class Http2ResponseEncoder {
public:
    explicit Http2ResponseEncoder(std::uint32_t table_size = 4096,
                                  hpack::Limits limits = {});
    Http2ResponseEncoder(const Http2ResponseEncoder&) = delete;
    Http2ResponseEncoder& operator=(const Http2ResponseEncoder&) = delete;
    void set_table_size(std::uint32_t size);

    // Supports final responses with owned buffered or streaming bodies.
    // WebSocket upgrades use the separate HTTP/1.1 path. Delivery completion remains the
    // transport caller's responsibility. frame_size is the peer's maximum
    // permitted payload size, bounded by the 24-bit frame length field.
    std::expected<Http2ResponseSendPlan, Http2ResponseError>
    plan(std::uint32_t stream_id, const Response& response, std::size_t frame_size,
         std::size_t max_stream_bytes=16u*1024u*1024u);

private:
    hpack::Encoder encoder_;
};

} // namespace cx::http
