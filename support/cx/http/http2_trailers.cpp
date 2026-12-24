// SPDX-License-Identifier: Apache-2.0
#include <cx/http/http2_trailers.hpp>
#include <algorithm>
#include <string_view>
#include <utility>

namespace cx::http {
namespace {

constexpr std::uint8_t headers_type = 1;
constexpr std::uint8_t continuation_type = 9;
constexpr std::uint8_t end_stream = 0x01;
constexpr std::uint8_t end_headers = 0x04;
constexpr std::uint8_t padded = 0x08;
constexpr std::uint8_t priority = 0x20;
constexpr std::size_t max_wire_payload = 0xFFFFFF;

bool valid_stream(std::uint32_t id) noexcept {
    return id != 0 && id <= 0x7FFFFFFFu;
}

bool valid_frame_size(std::size_t size) noexcept {
    return size != 0 && size <= max_wire_payload;
}

bool token_char(unsigned char c) noexcept {
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) return true;
    switch (c) {
    case '!': case '#': case '$': case '%': case '&': case '\'':
    case '*': case '+': case '-': case '.': case '^': case '_':
    case '`': case '|': case '~': return true;
    default: return false;
    }
}

bool forbidden(std::string_view name) noexcept {
    constexpr std::string_view names[] = {
        "connection", "keep-alive", "proxy-connection", "transfer-encoding",
        "upgrade", "te", "content-length", "host", "trailer", "content-encoding",
        "content-type", "content-range", "authorization", "proxy-authorization",
        "proxy-authenticate", "www-authenticate", "cache-control", "expect",
        "max-forwards", "range", "age", "date", "expires", "location",
        "retry-after", "vary", "warning"
    };
    for (auto candidate : names) {
        if (name == candidate) return true;
    }
    return false;
}

bool valid_value(std::string_view value) noexcept {
    if (!value.empty() && (value.front() == ' ' || value.front() == '\t' ||
                           value.back() == ' ' || value.back() == '\t')) return false;
    for (unsigned char c : value) {
        if ((c < 0x20 && c != '\t') || c == 0x7F) return false;
    }
    return true;
}

std::unexpected<Http2TrailersError> fail(Http2TrailersErrorCode code,
                                        std::size_t index = 0) {
    return std::unexpected(Http2TrailersError{code, index, {}});
}

} // namespace

Http2TrailersResult<void>
validate_http2_trailers(std::span<const hpack::Field> fields) {
    for (std::size_t i = 0; i < fields.size(); ++i) {
        const auto& field = fields[i];
        if (!field.name.empty() && field.name.front() == ':')
            return fail(Http2TrailersErrorCode::pseudo_header, i);
        if (field.name.empty()) return fail(Http2TrailersErrorCode::invalid_name, i);
        for (unsigned char c : field.name) {
            if (!token_char(c)) return fail(Http2TrailersErrorCode::invalid_name, i);
        }
        if (!valid_value(field.value)) return fail(Http2TrailersErrorCode::invalid_value, i);
        if (forbidden(field.name)) return fail(Http2TrailersErrorCode::forbidden_field, i);
    }
    return {};
}

Http2TrailersResult<std::vector<Http2Frame>>
make_http2_trailers(std::uint32_t stream_id,
                    std::span<const hpack::Field> fields,
                    hpack::Encoder& encoder,
                    std::size_t frame_size) {
    if (!valid_stream(stream_id)) return fail(Http2TrailersErrorCode::invalid_stream_id);
    if (!valid_frame_size(frame_size)) return fail(Http2TrailersErrorCode::invalid_frame_size);
    auto valid = validate_http2_trailers(fields);
    if (!valid) return std::unexpected(valid.error());
    auto block = encoder.encode(fields);
    if (!block) return std::unexpected(Http2TrailersError{
        Http2TrailersErrorCode::compression, 0, block.error()});

    std::vector<Http2Frame> frames;
    std::size_t offset = 0;
    do {
        const auto count = std::min(frame_size, block->size() - offset);
        Http2Frame frame;
        frame.type = frames.empty() ? headers_type : continuation_type;
        frame.flags = frames.empty() ? end_stream : 0;
        if (count == block->size() - offset) frame.flags |= end_headers;
        frame.stream_id = stream_id;
        frame.payload.reserve(count);
        for (std::size_t i = 0; i < count; ++i)
            frame.payload.push_back(static_cast<std::byte>((*block)[offset + i]));
        frames.push_back(std::move(frame));
        offset += count;
    } while (offset < block->size());
    return frames;
}

Http2TrailersResult<Http2Trailers>
extract_http2_trailers(std::span<const Http2Frame> frames,
                       hpack::Decoder& decoder,
                       std::size_t frame_size) {
    if (!valid_frame_size(frame_size)) return fail(Http2TrailersErrorCode::invalid_frame_size);
    if (frames.empty()) return fail(Http2TrailersErrorCode::empty_sequence);
    if (!valid_stream(frames.front().stream_id)) return fail(Http2TrailersErrorCode::invalid_stream_id);
    const auto stream_id = frames.front().stream_id;
    hpack::Block block;
    bool complete = false;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        const auto& frame = frames[i];
        if (complete) return fail(Http2TrailersErrorCode::unexpected_frame, i);
        if (frame.type != (i == 0 ? headers_type : continuation_type))
            return fail(Http2TrailersErrorCode::invalid_frame_type, i);
        if (frame.stream_id != stream_id) return fail(Http2TrailersErrorCode::stream_mismatch, i);
        if (frame.payload.size() > frame_size) return fail(Http2TrailersErrorCode::invalid_frame_size, i);
        // HTTP/2 receivers ignore unused flag bits.
        if (i == 0 && !(frame.flags & end_stream)) return fail(Http2TrailersErrorCode::invalid_flags, i);
        std::size_t begin = 0;
        std::size_t end = frame.payload.size();
        if (i == 0 && (frame.flags & padded)) {
            if (begin == end) return fail(Http2TrailersErrorCode::invalid_padding, i);
            auto padding = std::to_integer<unsigned>(frame.payload[begin++]);
            if (padding > end - begin) return fail(Http2TrailersErrorCode::invalid_padding, i);
            end -= padding;
        }
        if (i == 0 && (frame.flags & priority)) {
            if (end - begin < 5) return fail(Http2TrailersErrorCode::invalid_priority, i);
            std::uint32_t dependency = std::to_integer<std::uint32_t>(frame.payload[begin]) & 0x7Fu;
            for (std::size_t j = 1; j < 4; ++j)
                dependency = (dependency << 8) | std::to_integer<std::uint32_t>(frame.payload[begin + j]);
            if (dependency == stream_id) return fail(Http2TrailersErrorCode::invalid_priority, i);
            begin += 5;
        }
        for (std::size_t j = begin; j < end; ++j)
            block.push_back(std::to_integer<std::uint8_t>(frame.payload[j]));
        complete = (frame.flags & end_headers) != 0;
    }
    if (!complete) return fail(Http2TrailersErrorCode::incomplete_block, frames.size());
    auto fields = decoder.decode(block);
    if (!fields) return std::unexpected(Http2TrailersError{
        Http2TrailersErrorCode::compression, 0, fields.error()});
    auto valid = validate_http2_trailers(*fields);
    if (!valid) return std::unexpected(valid.error());
    return Http2Trailers{stream_id, std::move(*fields), true};
}

} // namespace cx::http
