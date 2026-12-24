// SPDX-License-Identifier: Apache-2.0
#include <cx/http/http2_trailers.hpp>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <vector>

using namespace cx::http;

namespace {

void round_trip() {
    hpack::Encoder encoder;
    hpack::Decoder decoder;
    const std::vector<hpack::Field> fields{
        {"grpc-status", "0", false},
        {"x-checksum", "abcdef0123456789", true},
        {"x-detail", "first", false},
        {"x-detail", "second", false}
    };
    auto frames = make_http2_trailers(3, fields, encoder, 3);
    assert(frames && frames->size() > 1);
    assert(frames->front().type == 1);
    assert((frames->front().flags & 1) != 0);
    assert((frames->front().flags & 4) == 0);
    for (std::size_t i = 1; i < frames->size(); ++i) {
        assert((*frames)[i].type == 9);
        assert(((*frames)[i].flags & 1) == 0);
        assert((*frames)[i].stream_id == 3);
    }
    assert((frames->back().flags & 4) != 0);
    auto result = extract_http2_trailers(*frames, decoder, 3);
    assert(result && result->stream_id == 3 && result->end_stream);
    assert(result->fields == fields);
    auto next = make_http2_trailers(5, fields, encoder, 64);
    assert(next);
    auto decoded = extract_http2_trailers(*next, decoder, 64);
    assert(decoded && decoded->fields == fields && decoded->stream_id == 5);
}

void empty_section() {
    hpack::Encoder encoder;
    hpack::Decoder decoder;
    auto frames = make_http2_trailers(1, {}, encoder, 16384);
    assert(frames && frames->size() == 1);
    assert(frames->front().flags == 5);
    auto result = extract_http2_trailers(*frames, decoder, 16384);
    assert(result && result->fields.empty() && result->end_stream);
}

void field_validation() {
    using Code = Http2TrailersErrorCode;
    const auto check = [](hpack::Field field, Code code) {
        std::vector<hpack::Field> fields{{"x-ok", "yes", false}, field};
        auto result = validate_http2_trailers(fields);
        assert(!result && result.error().code == code && result.error().index == 1);
    };
    check({":status", "200"}, Code::pseudo_header);
    check({"", "value"}, Code::invalid_name);
    check({"X-Test", "value"}, Code::invalid_name);
    check({"bad name", "value"}, Code::invalid_name);
    check({"x-test", "a\r\nb"}, Code::invalid_value);
    check({"x-test", std::string("a\0b", 3)}, Code::invalid_value);
    check({"x-test", " value"}, Code::invalid_value);
    check({"content-length", "0"}, Code::forbidden_field);
    check({"transfer-encoding", "chunked"}, Code::forbidden_field);
    check({"connection", "close"}, Code::forbidden_field);
    check({"host", "example.test"}, Code::forbidden_field);
    hpack::Encoder encoder;
    std::vector<hpack::Field> invalid{{":status", "200"}};
    auto result = make_http2_trailers(1, invalid, encoder, 16384);
    assert(!result && encoder.table_entries() == 0);
}

void sequence_validation() {
    using Code = Http2TrailersErrorCode;
    hpack::Encoder encoder;
    hpack::Decoder decoder;
    std::vector<hpack::Field> fields{{"x-test", "some value"}};
    auto invalid_id = make_http2_trailers(0, fields, encoder, 8);
    assert(!invalid_id && invalid_id.error().code == Code::invalid_stream_id);
    invalid_id = make_http2_trailers(0x80000001u, fields, encoder, 8);
    assert(!invalid_id && invalid_id.error().code == Code::invalid_stream_id);
    auto invalid_size = make_http2_trailers(1, fields, encoder, 0);
    assert(!invalid_size && invalid_size.error().code == Code::invalid_frame_size);
    auto empty = extract_http2_trailers({}, decoder, 8);
    assert(!empty && empty.error().code == Code::empty_sequence);
    auto frames = make_http2_trailers(1, fields, encoder, 2);
    assert(frames && frames->size() > 1);
    auto changed = *frames;
    changed.front().flags &= static_cast<std::uint8_t>(~1u);
    auto result = extract_http2_trailers(changed, decoder, 2);
    assert(!result && result.error().code == Code::invalid_flags);
    changed = *frames;
    changed[1].stream_id = 3;
    result = extract_http2_trailers(changed, decoder, 2);
    assert(!result && result.error().code == Code::stream_mismatch);
    changed = *frames;
    changed[1].type = 0;
    result = extract_http2_trailers(changed, decoder, 2);
    assert(!result && result.error().code == Code::invalid_frame_type);
    changed = *frames;
    changed.back().flags &= static_cast<std::uint8_t>(~4u);
    result = extract_http2_trailers(changed, decoder, 2);
    assert(!result && result.error().code == Code::incomplete_block);
    changed = *frames;
    changed.push_back(Http2Frame{});
    result = extract_http2_trailers(changed, decoder, 2);
    assert(!result && result.error().code == Code::unexpected_frame);
    result = extract_http2_trailers(*frames, decoder, 2);
    assert(result && result->fields == fields);
}

void padded_priority() {
    hpack::Encoder encoder;
    hpack::Decoder decoder;
    std::vector<hpack::Field> fields{{"x-result", "ok"}};
    auto frames = make_http2_trailers(3, fields, encoder, 16384);
    assert(frames && frames->size() == 1);
    auto& frame = frames->front();
    frame.flags |= 0x28;
    const std::vector<std::byte> prefix{
        std::byte{2}, std::byte{0}, std::byte{0}, std::byte{0},
        std::byte{1}, std::byte{15}
    };
    frame.payload.insert(frame.payload.begin(), prefix.begin(), prefix.end());
    frame.payload.push_back(std::byte{0});
    frame.payload.push_back(std::byte{0});
    auto result = extract_http2_trailers(*frames, decoder, 16384);
    assert(result && result->fields == fields);
}

void malformed_payloads() {
    using Code = Http2TrailersErrorCode;
    hpack::Decoder decoder;
    std::vector<Http2Frame> frames{{1, 0x0D, 1, {}}};
    auto result = extract_http2_trailers(frames, decoder, 16384);
    assert(!result && result.error().code == Code::invalid_padding);
    frames[0].payload = {std::byte{4}, std::byte{0}};
    result = extract_http2_trailers(frames, decoder, 16384);
    assert(!result && result.error().code == Code::invalid_padding);
    frames[0].flags = 0x25;
    frames[0].payload = {std::byte{0}};
    result = extract_http2_trailers(frames, decoder, 16384);
    assert(!result && result.error().code == Code::invalid_priority);
    frames[0].payload = {std::byte{0}, std::byte{0}, std::byte{0}, std::byte{1}, std::byte{0}};
    result = extract_http2_trailers(frames, decoder, 16384);
    assert(!result && result.error().code == Code::invalid_priority);
    frames[0].flags = 5;
    frames[0].payload = {std::byte{0x80}};
    result = extract_http2_trailers(frames, decoder, 16384);
    assert(!result && result.error().code == Code::compression);
    assert(result.error().compression_error.has_value());
}

void decoded_invalid_fields() {
    hpack::Encoder encoder;
    hpack::Decoder decoder;
    const std::vector<hpack::Field> fields{{":status", "200"}};
    auto block = encoder.encode(fields);
    assert(block);
    Http2Frame frame{1, 5, 1, {}};
    for (auto byte : *block) frame.payload.push_back(static_cast<std::byte>(byte));
    const std::vector<Http2Frame> frames{frame};
    auto result = extract_http2_trailers(frames, decoder, 16384);
    assert(!result && result.error().code == Http2TrailersErrorCode::pseudo_header);
}

} // namespace

int main() {
    round_trip();
    empty_section();
    field_validation();
    sequence_validation();
    padded_priority();
    malformed_payloads();
    decoded_invalid_fields();
}
