// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/http/http2_trailers.hpp>
#include <cstdint>
#include <span>

namespace cx::http {

// Accept a decoded inbound request trailing field section. The caller supplies
// the stream ID and END_STREAM flag from the initial trailing HEADERS frame.
// The returned section owns its fields and preserves their order, duplicates,
// and HPACK sensitivity flags. The input may be released after this call.
// Frame sequencing and HPACK decoding remain the connection's responsibility.
Http2TrailersResult<Http2Trailers>
request_trailers_from_http2(std::uint32_t stream_id,
                            bool end_stream,
                            std::span<const hpack::Field> fields);

// Assemble and decode one complete inbound trailing HEADERS/CONTINUATION
// sequence using the existing connection-direction HPACK decoder. END_STREAM
// is required on the initial HEADERS frame. Use the connection's decoder in
// wire order, including for field sections subsequently rejected as trailers.
// A compression error requires terminating the connection.
Http2TrailersResult<Http2Trailers>
extract_http2_request_trailers(std::span<const Http2Frame> frames,
                               hpack::Decoder& decoder,
                               std::size_t frame_size);

} // namespace cx::http
