// SPDX-License-Identifier: Apache-2.0

#include <array>
#include <cassert>
#include <cstddef>
#include <string_view>
#include <string>

#include <iostream>
#ifdef CX_CORE_MODULE_SIDE
import cx.core;
#else
#include <cx/core.hpp>
#endif

namespace {

cx::Bytes as_bytes(std::string_view s) {
    return std::as_bytes(std::span(s.data(), s.size()));
}

cx::TextView checked_view(std::string_view s) {
    auto view = cx::TextView::check(s);
    assert(view);
    return *view;
}

void expect_bytes(const cx::Buffer &buffer, std::string_view expected) {
    const auto bytes = buffer.bytes();
    assert(bytes.size() == expected.size());
    for (std::size_t i = 0; i < bytes.size(); ++i)
        assert(std::to_integer<unsigned char>(bytes[i]) == static_cast<unsigned char>(expected[i]));
}

void expect_base64_error(std::string_view input, cx::EncodingErrorKind kind,
                         std::size_t offset,
                         cx::Base64Padding padding = cx::Base64Padding::required) {
    auto result = cx::base64_decode(checked_view(input), cx::Base64Alphabet::standard, padding);
    assert(!result);
    assert(result.error().kind() == kind);
    assert(result.error().byte_offset() == offset);
}

void test_rfc_fixtures() {
    struct Fixture { std::string_view raw; std::string_view encoded; };
    constexpr std::array fixtures{
        Fixture{"", ""}, Fixture{"f", "Zg=="}, Fixture{"fo", "Zm8="},
        Fixture{"foo", "Zm9v"}, Fixture{"foob", "Zm9vYg=="},
        Fixture{"fooba", "Zm9vYmE="}, Fixture{"foobar", "Zm9vYmFy"}
    };
    for (const auto &f : fixtures) {
        auto encoded = cx::base64_encode(as_bytes(f.raw));
        assert(encoded && encoded->utf8() == f.encoded);
        auto decoded = cx::base64_decode(checked_view(f.encoded));
        assert(decoded);
        expect_bytes(*decoded, f.raw);
        auto owned_decoded = cx::base64_decode(*encoded);
        assert(owned_decoded);
        expect_bytes(*owned_decoded, f.raw);
        auto unpadded = cx::base64_encode(as_bytes(f.raw), cx::Base64Alphabet::standard,
                                          cx::Base64Padding::forbidden);
        assert(unpadded);
        auto unpadded_view = unpadded->view();
        assert(unpadded_view);
        auto unpadded_decoded = cx::base64_decode(*unpadded_view, cx::Base64Alphabet::standard,
                                                  cx::Base64Padding::forbidden);
        assert(unpadded_decoded);
        expect_bytes(*unpadded_decoded, f.raw);
        auto optional = cx::base64_decode(*unpadded, cx::Base64Alphabet::standard,
                                          cx::Base64Padding::optional);
        assert(optional);
        expect_bytes(*optional, f.raw);
    }
}

void test_binary_and_alphabets() {
    constexpr std::string_view raw("\0\xfb\xff\x80\0", 5);
    auto buffer = cx::Buffer::copy(as_bytes(raw));
    auto standard = cx::base64_encode(buffer);
    auto url = cx::base64_encode(buffer, cx::Base64Alphabet::url_safe,
                                  cx::Base64Padding::forbidden);
    assert(standard && standard->utf8() == "APv/gAA=");
    assert(url && url->utf8() == "APv_gAA");
    auto decoded = cx::base64_decode(*url, cx::Base64Alphabet::url_safe,
                                      cx::Base64Padding::optional);
    assert(decoded);
    expect_bytes(*decoded, raw);
    auto wrong_alphabet = cx::base64_decode(*url, cx::Base64Alphabet::standard,
                                             cx::Base64Padding::optional);
    assert(!wrong_alphabet);
    assert(wrong_alphabet.error().kind() == cx::EncodingErrorKind::invalid_character);
    assert(wrong_alphabet.error().byte_offset() == 3);
    auto lower = cx::hex_encode(buffer);
    auto upper = cx::hex_encode(buffer, cx::HexCase::upper);
    assert(lower && lower->utf8() == "00fbff8000");
    assert(upper && upper->utf8() == "00FBFF8000");
    auto hex = cx::hex_decode(*upper);
    assert(hex);
    expect_bytes(*hex, raw);
    auto mixed = cx::hex_decode(checked_view("00fBfF8000"));
    assert(mixed);
    expect_bytes(*mixed, raw);
}

void test_malformed() {
    using K = cx::EncodingErrorKind;
    expect_base64_error("A", K::invalid_length, 1);
    expect_base64_error("Zg", K::invalid_padding, 2);
    expect_base64_error("Zg=", K::invalid_padding, 3);
    expect_base64_error("Zg===", K::invalid_padding, 4);
    expect_base64_error("=AAA", K::invalid_padding, 0);
    expect_base64_error("A=AA", K::invalid_padding, 1);
    expect_base64_error("AA=A", K::invalid_padding, 3);
    expect_base64_error("Zg==", K::invalid_padding, 2, cx::Base64Padding::forbidden);
    expect_base64_error("Zh==", K::noncanonical_bits, 1);
    expect_base64_error("Zm9=", K::noncanonical_bits, 2);
    expect_base64_error("Zh", K::noncanonical_bits, 1, cx::Base64Padding::optional);
    expect_base64_error("Zm 8", K::invalid_character, 2);
    expect_base64_error("AA-_", K::invalid_character, 2);
    auto odd = cx::hex_decode(checked_view("abc"));
    assert(!odd && odd.error().kind() == K::invalid_length && odd.error().byte_offset() == 3);
    auto bad = cx::hex_decode(checked_view("00x1"));
    assert(!bad && bad.error().kind() == K::invalid_character && bad.error().byte_offset() == 2);
    auto nul = cx::hex_decode(checked_view(std::string_view("00\0f", 4)));
    assert(!nul && nul.error().kind() == K::invalid_character && nul.error().byte_offset() == 2);
}

void test_limits() {
    using K = cx::EncodingErrorKind;
    auto b64 = cx::base64_encode(as_bytes("f"), cx::Base64Alphabet::standard,
                                  cx::Base64Padding::required, 3);
    assert(!b64 && b64.error().kind() == K::output_limit);
    auto b64_ok = cx::base64_encode(as_bytes("f"), cx::Base64Alphabet::standard,
                                     cx::Base64Padding::forbidden, 2);
    assert(b64_ok && b64_ok->utf8() == "Zg");
    auto b64_dec = cx::base64_decode(checked_view("Zm8="), cx::Base64Alphabet::standard,
                                      cx::Base64Padding::required, 1);
    assert(!b64_dec && b64_dec.error().kind() == K::output_limit);
    auto hex = cx::hex_encode(as_bytes("fo"), cx::HexCase::lower, 3);
    assert(!hex && hex.error().kind() == K::output_limit);
    auto hex_dec = cx::hex_decode(checked_view("666f"), 1);
    assert(!hex_dec && hex_dec.error().kind() == K::output_limit);
    auto empty = cx::hex_decode(checked_view(""), 0);
    assert(empty && empty->empty());
}

} // namespace

int main() {
    test_rfc_fixtures();
    test_binary_and_alphabets();
    test_malformed();
    test_limits();
    std::string src("A\0B",3);
    auto encoded = cx::hex_encode(as_bytes(src));
    src.assign("xxx");
    assert(encoded && encoded->utf8() == "410042");
    auto decoded = cx::hex_decode(*encoded);
    assert(decoded);
    expect_bytes(*decoded, std::string_view("A\0B",3));
    std::cout << "TRACE hex owned bytes=" << decoded->bytes().size() << " encoded=" << encoded->utf8() << '\n';
}
