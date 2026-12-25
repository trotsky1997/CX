// SPDX-License-Identifier: Apache-2.0


#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <iostream>
#ifdef CX_CORE_MODULE_SIDE
import cx.core;
#else
#include <cx/core.hpp>
#endif

namespace {

void check(bool condition, const char *expression, int line) {
    if (!condition) {
        std::cerr << "Check failed at line " << line << ": " << expression << '\n';
        std::abort();
    }
}
#define CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

cx::Bytes bytes(std::string_view s) {
    return std::as_bytes(std::span(s.data(), s.size()));
}

std::string string_of(const cx::Buffer &buffer) {
    std::string out;
    for (std::byte b : buffer.bytes()) out.push_back(static_cast<char>(std::to_integer<unsigned char>(b)));
    return out;
}

void append(std::string &out, cx::Result<cx::Text, cx::EncodingError> result) {
    CHECK(result.has_value());
    auto view = result->view();
    CHECK(view.has_value());
    out.append(view->utf8());
}

void append(std::string &out, cx::Result<cx::Buffer, cx::EncodingError> result) {
    CHECK(result.has_value());
    out += string_of(*result);
}

template <class T>
void expect_error(const cx::Result<T, cx::EncodingError> &result,
                  cx::EncodingErrorKind kind, std::size_t offset) {
    CHECK(!result.has_value());
    CHECK(result.error().kind() == kind);
    CHECK(result.error().byte_offset() == offset);
}

void round_trip(std::string_view raw, cx::Base64Alphabet alphabet, cx::Base64Padding padding) {
    auto reference = cx::base64_encode(bytes(raw), alphabet, padding);
    CHECK(reference.has_value());
    auto view = reference->view();
    CHECK(view.has_value());
    const std::string encoded(view->utf8());

    for (std::size_t split = 0; split <= raw.size(); ++split) {
        cx::Base64Encoder encoder(alphabet, padding, encoded.size());
        std::string actual;
        append(actual, encoder.update(bytes(raw.substr(0, split))));
        append(actual, encoder.update(cx::Bytes{}));
        append(actual, encoder.update(bytes(raw.substr(split))));
        append(actual, encoder.finalize());
        CHECK(actual == encoded);
    }
    for (std::size_t split = 0; split <= encoded.size(); ++split) {
        cx::Base64Decoder decoder(alphabet, padding, raw.size());
        std::string actual;
        append(actual, decoder.update(std::string_view(encoded).substr(0, split)));
        append(actual, decoder.update(std::string_view{}));
        append(actual, decoder.update(std::string_view(encoded).substr(split)));
        append(actual, decoder.finalize());
        CHECK(actual == raw);
    }
    cx::Base64Encoder encoder(alphabet, padding);
    std::string actual;
    for (std::size_t i = 0; i < raw.size(); ++i)
        append(actual, encoder.update(bytes(raw.substr(i, 1))));
    append(actual, encoder.finalize());
    CHECK(actual == encoded);
    cx::Base64Decoder decoder(alphabet, padding);
    std::string decoded;
    for (std::size_t i = 0; i < actual.size(); ++i)
        append(decoded, decoder.update(std::string_view(actual).substr(i, 1)));
    append(decoded, decoder.finalize());
    CHECK(decoded == raw);
}

void invalid_splits(std::string_view input, cx::Base64Padding padding,
                    cx::EncodingErrorKind kind, std::size_t offset) {
    for (std::size_t split = 0; split <= input.size(); ++split) {
        cx::Base64Decoder decoder(cx::Base64Alphabet::standard, padding);
        auto first = decoder.update(input.substr(0, split));
        if (!first) {
            expect_error(first, kind, offset);
        } else {
            auto second = decoder.update(input.substr(split));
            if (!second) expect_error(second, kind, offset);
            else expect_error(decoder.finalize(), kind, offset);
        }
        expect_error(decoder.update(""), kind, offset);
        expect_error(decoder.finalize(), kind, offset);
    }
}

void test_errors() {
    using K = cx::EncodingErrorKind;
    using P = cx::Base64Padding;
    invalid_splits("A", P::required, K::invalid_length, 1);
    invalid_splits("A", P::optional, K::invalid_length, 1);
    invalid_splits("AA", P::required, K::invalid_padding, 2);
    invalid_splits("AA=", P::optional, K::invalid_padding, 3);
    invalid_splits("AA==", P::forbidden, K::invalid_padding, 2);
    invalid_splits("=AAA", P::required, K::invalid_padding, 0);
    invalid_splits("A===", P::required, K::invalid_padding, 1);
    invalid_splits("AA=A", P::required, K::invalid_padding, 3);
    invalid_splits("AA==A", P::required, K::invalid_padding, 4);
    invalid_splits("AAA==", P::required, K::invalid_padding, 4);
    invalid_splits("AAAA\n", P::required, K::invalid_character, 4);
    invalid_splits("AA-_", P::required, K::invalid_character, 2);
    invalid_splits("AB==", P::required, K::noncanonical_bits, 1);
    invalid_splits("AAB=", P::required, K::noncanonical_bits, 2);
    invalid_splits("AB", P::optional, K::noncanonical_bits, 1);
    invalid_splits("AAB", P::forbidden, K::noncanonical_bits, 2);
    cx::Base64Decoder url(cx::Base64Alphabet::url_safe);
    expect_error(url.update("AA+/"), K::invalid_character, 2);
}

void test_limits_and_lifecycle() {
    using K = cx::EncodingErrorKind;
    using P = cx::Base64Padding;
    using A = cx::Base64Alphabet;
    cx::Base64Encoder encoder(A::standard, P::required, 7);
    std::string out;
    append(out, encoder.update(bytes("abcd")));
    CHECK(out == "YWJj");
    expect_error(encoder.finalize(), K::output_limit, 0);
    expect_error(encoder.update(bytes("x")), K::output_limit, 0);
    cx::Base64Encoder short_encoder(A::standard, P::forbidden, 2);
    out.clear();
    append(out, short_encoder.update(bytes("f")));
    append(out, short_encoder.finalize());
    CHECK(out == "Zg");
    expect_error(short_encoder.update(cx::Bytes{}), K::invalid_length, 1);
    cx::Base64Decoder decoder(A::standard, P::required, 3);
    out.clear();
    append(out, decoder.update("YWJj"));
    CHECK(out == "abc");
    expect_error(decoder.update("ZA=="), K::output_limit, 0);
    expect_error(decoder.finalize(), K::output_limit, 0);
    cx::Base64Decoder tail(A::standard, P::optional, 0);
    CHECK(tail.update("Zg").has_value());
    expect_error(tail.finalize(), K::output_limit, 0);
    cx::Base64Decoder empty(A::standard, P::required, 0);
    CHECK(empty.update("").has_value());
    CHECK(empty.finalize().has_value());
    expect_error(empty.finalize(), K::invalid_length, 0);
}

void test_vectors() {
    using A = cx::Base64Alphabet;
    using P = cx::Base64Padding;
    const std::array<std::string_view, 7> plain = {"", "f", "fo", "foo", "foob", "fooba", "foobar"};
    const std::array<std::string_view, 7> encoded = {"", "Zg==", "Zm8=", "Zm9v", "Zm9vYg==", "Zm9vYmE=", "Zm9vYmFy"};
    for (std::size_t i = 0; i < plain.size(); ++i) {
        cx::Base64Encoder encoder;
        std::string out;
        append(out, encoder.update(bytes(plain[i])));
        append(out, encoder.finalize());
        CHECK(out == encoded[i]);
        for (A a : {A::standard, A::url_safe})
            for (P p : {P::required, P::forbidden, P::optional}) round_trip(plain[i], a, p);
        cx::Base64Decoder optional(A::standard, P::optional);
        out.clear();
        auto unpadded = encoded[i];
        while (!unpadded.empty() && unpadded.back() == '=') unpadded.remove_suffix(1);
        append(out, optional.update(unpadded));
        append(out, optional.finalize());
        CHECK(out == plain[i]);
    }
    std::string binary;
    for (unsigned i = 0; i < 256; ++i) binary.push_back(static_cast<char>(i));
    for (A a : {A::standard, A::url_safe})
        for (P p : {P::required, P::forbidden, P::optional}) round_trip(binary, a, p);
    cx::Base64Encoder url(A::url_safe);
    std::string out;
    const std::array<std::byte, 3> special = {std::byte{0xfb}, std::byte{0xff}, std::byte{0xff}};
    append(out, url.update(cx::Bytes(special)));
    append(out, url.finalize());
    CHECK(out == "-___");
}

} // namespace

int main() {
    cx::HexEncoder hex(cx::HexCase::upper, 4);
    std::string input = "Az";
    auto first = hex.update(bytes(std::string_view(input).substr(0,1)));
    auto second = hex.update(bytes(std::string_view(input).substr(1)));
    input = "xx";
    std::string encoded;
    append(encoded, std::move(first));
    append(encoded, std::move(second));
    append(encoded, hex.finalize());
    CHECK(encoded == "417A");
    for (std::size_t split = 0; split <= encoded.size(); ++split) {
        cx::HexDecoder decoder(2);
        std::string out;
        append(out, decoder.update(std::string_view(encoded).substr(0, split)));
        append(out, decoder.update(std::string_view(encoded).substr(split)));
        append(out, decoder.finalize());
        CHECK(out == "Az");
    }
    cx::HexDecoder invalid;
    CHECK(invalid.update("4"));
    expect_error(invalid.update("g"), cx::EncodingErrorKind::invalid_character, 1);
    expect_error(invalid.finalize(), cx::EncodingErrorKind::invalid_character, 1);
    cx::HexDecoder odd;
    CHECK(odd.update("F"));
    expect_error(odd.finalize(), cx::EncodingErrorKind::invalid_length, 1);
    cx::HexDecoder limited(1);
    CHECK(limited.update("41"));
    expect_error(limited.update("7A"), cx::EncodingErrorKind::output_limit, 0);
    std::cout << "TRACE hex retained chunk=" << encoded << " split_cases=5 sticky_offset=1\n";
    test_vectors();
    test_errors();
    test_limits_and_lifecycle();
}
