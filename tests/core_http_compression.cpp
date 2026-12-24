// SPDX-License-Identifier: Apache-2.0
#include <cx/http/compression.hpp>
#include <cx/http/compression_filter.hpp>

#include <cassert>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace cx::http;

Bytes bytes_of(std::string_view text) {
    return {reinterpret_cast<const std::byte*>(text.data()), text.size()};
}

std::string text_of(const std::vector<std::byte>& bytes) {
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

void test_bounded_gzip_round_trip_and_empty_input() {
    constexpr std::string_view input =
        "A literal in-memory payload for gzip round-trip coverage.";

    CompressionOptions options;
    options.max_input = input.size();
    options.max_output = 1024;
    options.chunk_bytes = 7;

    auto encoded = gzip_encode(bytes_of(input), options);
    assert(encoded.has_value());
    assert(!encoded->empty());

    auto decoded = inflate(Bytes{encoded->data(), encoded->size()}, ContentCoding::gzip, options);
    assert(decoded.has_value());
    assert(text_of(*decoded) == input);

    auto encoded_empty = gzip_encode(Bytes{}, options);
    assert(encoded_empty.has_value());
    auto decoded_empty = inflate(Bytes{encoded_empty->data(), encoded_empty->size()},
                                 ContentCoding::gzip, options);
    assert(decoded_empty.has_value());
    assert(decoded_empty->empty());
}

void test_invalid_streams_and_unsupported_coding() {
    constexpr std::string_view input = "literal stream data";
    auto encoded = gzip_encode(bytes_of(input));
    assert(encoded.has_value());
    assert(encoded->size() > 1);

    std::vector<std::byte> truncated = *encoded;
    truncated.pop_back();
    auto truncated_result = inflate(Bytes{truncated.data(), truncated.size()}, ContentCoding::gzip);
    assert(!truncated_result.has_value());
    assert(truncated_result.error().code == CompressionErrorCode::truncated ||
           truncated_result.error().code == CompressionErrorCode::invalid_data);

    constexpr std::byte invalid_data[] = {std::byte{0x01}, std::byte{0x02}, std::byte{0x03}};
    auto invalid_result = inflate(Bytes{invalid_data, sizeof(invalid_data)}, ContentCoding::gzip);
    assert(!invalid_result.has_value());
    assert(invalid_result.error().code == CompressionErrorCode::invalid_data ||
           invalid_result.error().code == CompressionErrorCode::truncated);

    auto unsupported = inflate(bytes_of(input), static_cast<ContentCoding>(99));
    assert(!unsupported.has_value());
    assert(unsupported.error().code == CompressionErrorCode::unsupported_coding);
}

void test_output_limit() {
    constexpr std::string_view input = "payload larger than the permitted decoded output";
    auto encoded = gzip_encode(bytes_of(input));
    assert(encoded.has_value());

    CompressionOptions options;
    options.max_output = 4;
    options.chunk_bytes = 2;
    auto decoded = inflate(Bytes{encoded->data(), encoded->size()}, ContentCoding::gzip, options);
    assert(!decoded.has_value());
    assert(decoded.error().code == CompressionErrorCode::output_limit);
}

void test_filter_compression_and_existing_headers() {
    Request request;
    assert(request.headers.append("Accept-Encoding", "gzip").has_value());

    Response response;
    constexpr std::string_view body =
        "repeated response text repeated response text repeated response text";
    response.body.assign(bytes_of(body).begin(), bytes_of(body).end());
    assert(response.headers.append("Content-Length", "999").has_value());
    assert(response.headers.append("Vary", "Accept-Language").has_value());

    auto outcome = apply_compression_filter_detailed(request, std::move(response));
    assert(outcome.compressed);
    assert(!outcome.failure.has_value());
    assert(outcome.response.headers.first("Content-Encoding").value_or("") == "gzip");
    assert(outcome.response.headers.first("Content-Length").value_or("") ==
           std::to_string(outcome.response.body.size()));
    const auto vary = outcome.response.headers.first("Vary");
    assert(vary.has_value());
    assert(*vary == "Accept-Language, Accept-Encoding");

    auto decoded = inflate(Bytes{outcome.response.body.data(), outcome.response.body.size()},
                           ContentCoding::gzip);
    assert(decoded.has_value());
    assert(text_of(*decoded) == body);

    // An existing content coding is preserved and the filter leaves the body alone.
    Response already_encoded;
    already_encoded.body.assign(bytes_of("already encoded").begin(), bytes_of("already encoded").end());
    assert(already_encoded.headers.append("Content-Encoding", "br").has_value());
    const auto original_body = already_encoded.body;
    auto preserved = apply_compression_filter_detailed(request, std::move(already_encoded));
    assert(!preserved.compressed);
    assert(preserved.response.headers.first("Content-Encoding").value_or("") == "br");
    assert(preserved.response.body == original_body);
}

} // namespace

int main() {
    test_bounded_gzip_round_trip_and_empty_input();
    test_invalid_streams_and_unsupported_coding();
    test_output_limit();
    test_filter_compression_and_existing_headers();
}
