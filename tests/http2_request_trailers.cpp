// SPDX-License-Identifier: Apache-2.0
#include <cx/http/http2_request_trailers.hpp>

#include <cstdlib>
#include <string>
#include <vector>

namespace {

void require(bool condition) {
    if (!condition) {
        std::abort();
    }
}

void test_owned_trailers() {
    using namespace cx::http;
    std::vector<hpack::Field> fields{
        {"digest", "sha-256=abc", false},
        {"x-checksum", "first", true},
        {"x-checksum", "second", false}
    };
    auto result = request_trailers_from_http2(3, true, fields);
    require(result.has_value());
    require(result->stream_id == 3);
    require(result->end_stream);
    require(result->fields == fields);
    fields[0].value = "changed";
    fields.clear();
    require(result->fields.size() == 3);
    require(result->fields[0].value == "sha-256=abc");
    require(result->fields[1].never_index);
    require(result->fields[2].value == "second");
}

void test_pseudo_fields() {
    using namespace cx::http;
    for (const char* name : {":method", ":path", ":authority", ":status", ":unknown"}) {
        std::vector<hpack::Field> fields{
            {"x-checksum", "abc", false},
            {name, "value", false}
        };
        auto result = request_trailers_from_http2(1, true, fields);
        require(!result.has_value());
        require(result.error().code == Http2TrailersErrorCode::pseudo_header);
        require(result.error().index == 1);
    }
}

void test_end_stream_and_stream_id() {
    using namespace cx::http;
    auto empty = request_trailers_from_http2(1, true, {});
    require(empty.has_value());
    require(empty->fields.empty());
    auto missing_end = request_trailers_from_http2(1, false, {});
    require(!missing_end.has_value());
    require(missing_end.error().code == Http2TrailersErrorCode::invalid_flags);
    for (auto id : {0U, 0x80000000U}) {
        auto invalid = request_trailers_from_http2(id, true, {});
        require(!invalid.has_value());
        require(invalid.error().code == Http2TrailersErrorCode::invalid_stream_id);
    }
}

void test_invalid_fields() {
    using namespace cx::http;
    std::vector<hpack::Field> uppercase{{"X-Checksum", "abc", false}};
    auto name = request_trailers_from_http2(1, true, uppercase);
    require(!name.has_value());
    require(name.error().code == Http2TrailersErrorCode::invalid_name);

    std::vector<hpack::Field> newline{{"x-checksum", "abc\r\ndef", false}};
    auto value = request_trailers_from_http2(1, true, newline);
    require(!value.has_value());
    require(value.error().code == Http2TrailersErrorCode::invalid_value);

    std::vector<hpack::Field> length{{"content-length", "3", false}};
    auto forbidden = request_trailers_from_http2(1, true, length);
    require(!forbidden.has_value());
    require(forbidden.error().code == Http2TrailersErrorCode::forbidden_field);
}

void test_hpack_round_trip() {
    using namespace cx::http;
    hpack::Encoder encoder;
    hpack::Decoder decoder;
    std::vector<hpack::Field> fields{{"x-checksum", "abc", false}};
    auto frames = make_http2_trailers(5, fields, encoder, 16384);
    require(frames.has_value());
    auto result = extract_http2_request_trailers(*frames, decoder, 16384);
    require(result.has_value());
    require(result->stream_id == 5);
    require(result->end_stream);
    require(result->fields == fields);

    auto empty = extract_http2_request_trailers({}, decoder, 16384);
    require(!empty.has_value());
    require(empty.error().code == Http2TrailersErrorCode::empty_sequence);
}

} // namespace

int main() {
    test_owned_trailers();
    test_pseudo_fields();
    test_end_stream_and_stream_id();
    test_invalid_fields();
    test_hpack_round_trip();
}
