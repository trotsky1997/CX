// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/http/http2_frame.hpp>
#include <cx/http/http2_message.hpp>
#include <cx/http/hpack.hpp>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <vector>

namespace cx::http {

enum class Http2TrailersErrorCode {
    invalid_stream_id,
    invalid_frame_size,
    empty_sequence,
    invalid_frame_type,
    stream_mismatch,
    invalid_flags,
    invalid_padding,
    invalid_priority,
    incomplete_block,
    unexpected_frame,
    invalid_name,
    invalid_value,
    pseudo_header,
    forbidden_field,
    compression
};

struct Http2TrailersError {
    Http2TrailersErrorCode code;
    // Field or frame index, depending on the operation.
    std::size_t index = 0;
    std::optional<hpack::Error> compression_error{};
};

template<class T>
using Http2TrailersResult = std::expected<T, Http2TrailersError>;

// A decoded trailing field section. END_STREAM belongs to the initial
// HEADERS frame even when the field block uses CONTINUATION frames.
struct Http2Trailers {
    std::uint32_t stream_id = 0;
    std::vector<hpack::Field> fields;
    bool end_stream = true;
};

// Validate a trailing field section without modifying its fields. Names must
// be lowercase HTTP tokens. Pseudo-headers and fields prohibited in trailers
// are rejected. Duplicate fields and their order are retained.
Http2TrailersResult<void>
validate_http2_trailers(std::span<const hpack::Field> fields);

// Encode a complete trailing field section. The returned HEADERS frame carries
// END_STREAM, and the last frame carries END_HEADERS. The encoder must be the
// connection's outbound encoder. Transmit the frames contiguously in order.
Http2TrailersResult<std::vector<Http2Frame>>
make_http2_trailers(std::uint32_t stream_id,
                    std::span<const hpack::Field> fields,
                    hpack::Encoder& encoder,
                    std::size_t frame_size);

// Decode exactly one complete HEADERS/CONTINUATION sequence. Padding and
// optional HEADERS priority information are removed before HPACK decoding.
// Use the connection's inbound decoder. A compression error makes the
// connection unusable, as with any HPACK decoding failure.
Http2TrailersResult<Http2Trailers>
extract_http2_trailers(std::span<const Http2Frame> frames,
                       hpack::Decoder& decoder,
                       std::size_t frame_size);

} // namespace cx::http
