// SPDX-License-Identifier: Apache-2.0
#include <cx/http/http2_request_trailers.hpp>

#include <utility>
#include <vector>

namespace cx::http {

Http2TrailersResult<Http2Trailers>
request_trailers_from_http2(std::uint32_t stream_id,
                            bool end_stream,
                            std::span<const hpack::Field> fields) {
    if (stream_id == 0 || stream_id > 0x7fffffffU) {
        return std::unexpected(Http2TrailersError{
            Http2TrailersErrorCode::invalid_stream_id});
    }
    if (!end_stream) {
        return std::unexpected(Http2TrailersError{
            Http2TrailersErrorCode::invalid_flags});
    }

    // Shared HTTP/2 trailer validation checks lowercase names, values,
    // pseudo-fields, and prohibited fields.
    auto valid = validate_http2_trailers(fields);
    if (!valid) {
        return std::unexpected(valid.error());
    }

    Http2Trailers trailers;
    trailers.stream_id = stream_id;
    trailers.end_stream = true;
    trailers.fields.assign(fields.begin(), fields.end());
    return trailers;
}

Http2TrailersResult<Http2Trailers>
extract_http2_request_trailers(std::span<const Http2Frame> frames,
                               hpack::Decoder& decoder,
                               std::size_t frame_size) {
    // The shared assembler removes padding and priority information, checks
    // stream continuity and flags, and decodes the complete HPACK block.
    auto trailers = extract_http2_trailers(frames, decoder, frame_size);
    if (!trailers) {
        return std::unexpected(trailers.error());
    }
    if (trailers->stream_id == 0 || trailers->stream_id > 0x7fffffffU) {
        return std::unexpected(Http2TrailersError{
            Http2TrailersErrorCode::invalid_stream_id});
    }
    if (!trailers->end_stream) {
        return std::unexpected(Http2TrailersError{
            Http2TrailersErrorCode::invalid_flags});
    }
    auto valid = validate_http2_trailers(trailers->fields);
    if (!valid) {
        return std::unexpected(valid.error());
    }
    return std::move(*trailers);
}

} // namespace cx::http
