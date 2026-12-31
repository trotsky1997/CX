// SPDX-License-Identifier: Apache-2.0
#include "codec.hpp"
#include "codec_padding.hpp"
#include <array>
#include <stdexcept>

namespace cx {
std::string hex_bytes(std::string_view bytes) {
    constexpr char digits[] = "0123456789abcdef";
    std::string out;
    if (bytes.size() > out.max_size() / 2)
        throw std::length_error("hex output too long");
    out.resize(bytes.size() * 2);
    size_t n = 0;
    for (unsigned char c : bytes) {
        out[n++] = digits[c >> 4];
        out[n++] = digits[c & 15];
    }
    return out;
}
namespace {
constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
constexpr auto table = [] {
    std::array<unsigned char, 256> result{};
    result.fill(0xff);
    for (unsigned i = 0; i < 64; ++i)
        result[static_cast<unsigned char>(alphabet[i])] = i;
    return result;
}();
} // namespace
std::string base64(std::string_view bytes) {
    std::string out;
    if (bytes.size() > out.max_size() / 4 * 3)
        throw std::length_error("base64 output too long");
    out.resize((bytes.size() + 2) / 3 * 4, '=');
    size_t n = 0;
    for (size_t i = 0; i < bytes.size(); i += 3) {
        unsigned v = static_cast<unsigned char>(bytes[i]) << 16;
        if (i + 1 < bytes.size())
            v |= static_cast<unsigned char>(bytes[i + 1]) << 8;
        if (i + 2 < bytes.size())
            v |= static_cast<unsigned char>(bytes[i + 2]);
        out[n++] = alphabet[v >> 18];
        out[n++] = alphabet[(v >> 12) & 63];
        if (i + 1 < bytes.size())
            out[n++] = alphabet[(v >> 6) & 63];
        if (i + 2 < bytes.size())
            out[n++] = alphabet[v & 63];
    }
    return out;
}
std::optional<std::string> unbase64(std::string_view text, size_t limit) {
    if (text.size() % 4)
        return std::nullopt;
    const unsigned pad = codec_detail::base64_padding(text);
    size_t size = text.size() / 4 * 3 - pad;
    if (size > limit)
        return std::nullopt;
    std::string out(size, '\0');
    size_t n = 0;
    const auto end = text.size() - pad;
    auto val = [&](size_t pos) -> unsigned { return table[static_cast<unsigned char>(text[pos])]; };
    for (size_t i = 0; i < text.size(); i += 4) {
        unsigned a = val(i), b = val(i + 1), c = i + 2 < end ? val(i + 2) : 0,
                 d = i + 3 < end ? val(i + 3) : 0;
        if ((a | b | c | d) > 63)
            return std::nullopt;
        if ((i + 2 == end && (b & 15)) || (i + 3 == end && (c & 3)))
            return std::nullopt;
        out[n++] = static_cast<char>((a << 2) | (b >> 4));
        if (i + 2 < end)
            out[n++] = static_cast<char>((b << 4) | (c >> 2));
        if (i + 3 < end)
            out[n++] = static_cast<char>((c << 6) | d);
    }
    return out;
}
} // namespace cx
