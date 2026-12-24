// SPDX-License-Identifier: Apache-2.0
#include <cx/http/form_writer.hpp>

#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <variant>

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void test_round_trip() {
    cx::http::FormWriter writer;
    require(writer.empty(), "new writer is empty");
    auto empty = writer.encode();
    require(empty && empty->empty(), "empty encoding");

    require(writer.append_utf8("tag", "one two").has_value(), "append first tag");
    require(writer.append_utf8("tag", "a+b%&=").has_value(), "append second tag");
    require(writer.append_utf8("city", "\xE6\x9D\xB1\xE4\xBA\xAC").has_value(), "append UTF-8");
    require(writer.append_utf8("empty", "").has_value(), "append empty value");
    require(writer.size() == 4, "field count");

    auto encoded = writer.encode();
    require(encoded.has_value(), "encode succeeds");
    require(*encoded == "tag=one+two&tag=a%2Bb%25%26%3D&city=%E6%9D%B1%E4%BA%AC&empty=", "form escaping");

    auto body = writer.encode_body();
    require(body.has_value(), "encode body succeeds");
    auto packaged = writer.encode_with_header();
    require(packaged.has_value(), "encode with header succeeds");
    require(packaged->body == *body, "body representations match");
    require(packaged->content_type == cx::http::kFormUrlEncodedContentType, "content type");

    auto parsed = cx::http::Form::parse_body(
        std::span<const std::byte>(packaged->body), std::string_view(packaged->content_type));
    require(parsed.has_value(), "parse encoded body");
    require(parsed->size() == 4 && parsed->count("tag") == 2, "ordered duplicates survive");
    auto reencoded = parsed->encode();
    require(reencoded && *reencoded == *encoded, "round trip preserves order and values");

    writer.clear();
    require(writer.empty(), "clear resets writer");
    require(!encoded->empty() && !body->empty(), "encoded results own their storage");
}

void test_output_bound() {
    cx::http::FormOptions options;
    options.max_output_bytes = 3;
    cx::http::FormWriter writer(options);
    require(writer.append_utf8("x", "&").has_value(), "append bounded field");
    auto result = writer.encode();
    require(!result, "escaped output exceeds limit");
    const auto* error = std::get_if<cx::http::FormSizeError>(&result.error());
    require(error && error->code == cx::http::FormSizeErrorCode::output_too_large,
        "output size error");
    require(!writer.encode_body(), "body obeys output limit");
    require(!writer.encode_with_header(), "packaged body obeys output limit");
}

} // namespace

int main() {
    test_round_trip();
    test_output_bound();
    return EXIT_SUCCESS;
}
