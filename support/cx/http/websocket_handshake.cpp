// SPDX-License-Identifier: Apache-2.0

#include <cx/http/websocket_handshake.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cx::http {
namespace {

constexpr std::string_view base64_alphabet =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
constexpr std::string_view websocket_guid = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";

char ascii_lower(char c) noexcept {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
}

bool ascii_equal(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (ascii_lower(a[i]) != ascii_lower(b[i])) return false;
    return true;
}

std::string_view trim_ows(std::string_view s) noexcept {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    return s;
}

bool token_char(char c) noexcept {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9')) return true;
    return std::string_view("!#$%&'*+-.^_`|~").find(c) != std::string_view::npos;
}

bool token(std::string_view s) noexcept {
    return !s.empty() && std::all_of(s.begin(), s.end(), token_char);
}

// Parse repeated comma-separated fields. Empty list elements are ignored
// according to HTTP list parsing rules. Nonempty elements must be valid.
bool parse_list(const std::vector<std::string_view>& fields,
                std::vector<std::string_view>& items, bool upgrade = false) {
    for (auto field : fields) {
        for (;;) {
            const auto comma = field.find(',');
            const auto item = trim_ows(field.substr(0, comma));
            if (!item.empty()) {
                const auto slash = upgrade ? item.find('/') : std::string_view::npos;
                if (slash == std::string_view::npos) {
                    if (!token(item)) return false;
                } else if (!token(item.substr(0, slash)) ||
                           !token(item.substr(slash + 1))) {
                    return false;
                }
                items.push_back(item);
            }
            if (comma == std::string_view::npos) break;
            field.remove_prefix(comma + 1);
        }
    }
    return true;
}

bool contains_ci(const std::vector<std::string_view>& items, std::string_view value) {
    return std::any_of(items.begin(), items.end(), [value](auto item) {
        return ascii_equal(item, value);
    });
}

int base64_value(char c) noexcept {
    const auto pos = base64_alphabet.find(c);
    return pos == std::string_view::npos ? -1 : static_cast<int>(pos);
}

// A canonical base64 encoding of 16 bytes has 22 alphabet characters and
// two padding characters. Check unused bits as well as decoded length.
bool valid_key(std::string_view key) noexcept {
    if (key.size() != 24 || key[22] != '=' || key[23] != '=') return false;
    for (std::size_t i = 0; i < 22; ++i)
        if (base64_value(key[i]) < 0) return false;
    return (base64_value(key[21]) & 15) == 0;
}

// SHA-1 as required by RFC 6455 for the public handshake calculation.
// Input is bounded to the 24-byte key followed by the 36-byte GUID.
std::array<std::uint8_t, 20> handshake_sha1(std::string_view key) {
    std::array<std::uint8_t, 128> blocks{};
    std::size_t length = 0;
    for (char c : key) blocks[length++] = static_cast<std::uint8_t>(c);
    for (char c : websocket_guid) blocks[length++] = static_cast<std::uint8_t>(c);
    blocks[length] = 0x80;
    const std::uint64_t bits = static_cast<std::uint64_t>(length) * 8;
    for (unsigned i = 0; i < 8; ++i)
        blocks[127 - i] = static_cast<std::uint8_t>(bits >> (8 * i));

    std::array<std::uint32_t, 5> state{
        0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u, 0xc3d2e1f0u};
    for (std::size_t offset = 0; offset < blocks.size(); offset += 64) {
        std::array<std::uint32_t, 80> w{};
        for (std::size_t i = 0; i < 16; ++i) {
            const auto p = offset + 4 * i;
            w[i] = (static_cast<std::uint32_t>(blocks[p]) << 24) |
                   (static_cast<std::uint32_t>(blocks[p + 1]) << 16) |
                   (static_cast<std::uint32_t>(blocks[p + 2]) << 8) |
                    static_cast<std::uint32_t>(blocks[p + 3]);
        }
        for (std::size_t i = 16; i < 80; ++i)
            w[i] = std::rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        auto a = state[0], b = state[1], c = state[2], d = state[3], e = state[4];
        for (std::size_t i = 0; i < 80; ++i) {
            std::uint32_t f, k;
            if (i < 20) {
                f = (b & c) | (~b & d);
                k = 0x5a827999u;
            } else if (i < 40) {
                f = b ^ c ^ d;
                k = 0x6ed9eba1u;
            } else if (i < 60) {
                f = (b & c) | (b & d) | (c & d);
                k = 0x8f1bbcdcu;
            } else {
                f = b ^ c ^ d;
                k = 0xca62c1d6u;
            }
            const auto next = std::rotl(a, 5) + f + e + k + w[i];
            e = d;
            d = c;
            c = std::rotl(b, 30);
            b = a;
            a = next;
        }
        state[0] += a;
        state[1] += b;
        state[2] += c;
        state[3] += d;
        state[4] += e;
    }
    std::array<std::uint8_t, 20> digest{};
    for (std::size_t i = 0; i < state.size(); ++i)
        for (unsigned j = 0; j < 4; ++j)
            digest[4 * i + j] = static_cast<std::uint8_t>(state[i] >> (24 - 8 * j));
    return digest;
}

std::string base64_digest(const std::array<std::uint8_t, 20>& bytes) {
    std::string out;
    out.reserve(28);
    for (std::size_t i = 0; i < bytes.size(); i += 3) {
        const auto a = static_cast<std::uint32_t>(bytes[i]);
        const auto b = i + 1 < bytes.size() ? static_cast<std::uint32_t>(bytes[i + 1]) : 0u;
        const auto c = i + 2 < bytes.size() ? static_cast<std::uint32_t>(bytes[i + 2]) : 0u;
        const auto value = (a << 16) | (b << 8) | c;
        out.push_back(base64_alphabet[(value >> 18) & 63]);
        out.push_back(base64_alphabet[(value >> 12) & 63]);
        out.push_back(i + 1 < bytes.size() ? base64_alphabet[(value >> 6) & 63] : '=');
        out.push_back(i + 2 < bytes.size() ? base64_alphabet[value & 63] : '=');
    }
    return out;
}

WebSocketHandshakeError failure(WebSocketHandshakeErrorCode code) {
    Response response;
    switch (code) {
    case WebSocketHandshakeErrorCode::bad_request:
        response.status = 400;
        response.reason = "Bad Request";
        break;
    case WebSocketHandshakeErrorCode::unsupported_version:
        response.status = 426;
        response.reason = "Upgrade Required";
        (void)response.headers.set("Sec-WebSocket-Version", "13");
        (void)response.headers.set("Upgrade", "websocket");
        (void)response.headers.set("Connection", "Upgrade");
        break;
    case WebSocketHandshakeErrorCode::forbidden_origin:
        response.status = 403;
        response.reason = "Forbidden";
        break;
    }
    return {code, response.status, std::move(response)};
}

} // namespace

WebSocketHandshakeResult websocket_handshake(
    const Request& request, const WebSocketHandshakeOptions& options) {
    const auto bad = [] { return failure(WebSocketHandshakeErrorCode::bad_request); };
    if (request.method != "GET" || request.version != "HTTP/1.1" || !request.body.empty())
        return bad();

    // HTTP/1.1 requests require a single nonempty Host field.
    const auto hosts = request.headers.all("Host");
    if (hosts.size() != 1 || trim_ows(hosts.front()).empty()) return bad();

    std::vector<std::string_view> upgrade, connection;
    if (!parse_list(request.headers.all("Upgrade"), upgrade, true) ||
        !parse_list(request.headers.all("Connection"), connection) ||
        !contains_ci(upgrade, "websocket") || !contains_ci(connection, "upgrade"))
        return bad();

    const auto versions = request.headers.all("Sec-WebSocket-Version");
    if (versions.size() != 1) return bad();
    const auto version = trim_ows(versions.front());
    // The request version is a decimal integer in the range 0..255.
    if (version.empty() || version.size() > 3 ||
        (version.size() > 1 && version.front() == '0')) return bad();
    unsigned version_number = 0;
    for (char c : version) {
        if (c < '0' || c > '9') return bad();
        version_number = version_number * 10 + static_cast<unsigned>(c - '0');
    }
    if (version_number > 255) return bad();

    const auto keys = request.headers.all("Sec-WebSocket-Key");
    if (keys.size() != 1) return bad();
    const auto key = trim_ows(keys.front());
    if (!valid_key(key)) return bad();
    if (version_number != 13)
        return failure(WebSocketHandshakeErrorCode::unsupported_version);

    std::vector<std::string_view> offered;
    if (!parse_list(request.headers.all("Sec-WebSocket-Protocol"), offered)) return bad();
    for (std::size_t i = 0; i < offered.size(); ++i)
        for (std::size_t j = 0; j < i; ++j)
            if (offered[i] == offered[j]) return bad();

    std::optional<std::string_view> selected_protocol;
    if (options.selected_subprotocol) {
        const auto& selected = *options.selected_subprotocol;
        if (!token(selected) ||
            std::find(options.supported_subprotocols.begin(),
                      options.supported_subprotocols.end(), selected) ==
                options.supported_subprotocols.end() ||
            std::find(offered.begin(), offered.end(), selected) == offered.end())
            return bad();
        selected_protocol = selected;
    } else if (options.select_first_supported) {
        const auto choice = std::find_if(options.supported_subprotocols.begin(), options.supported_subprotocols.end(),
            [&](const auto& supported) {
                return std::find(offered.begin(), offered.end(), supported) != offered.end();
            });
        if (choice != options.supported_subprotocols.end()) selected_protocol = *choice;
    }

    const auto origins = request.headers.all("Origin");
    if (origins.size() > 1) return bad();
    std::optional<std::string_view> origin;
    if (!origins.empty()) {
        origin = trim_ows(origins.front());
        if (origin->empty()) return bad();
    }
    if (options.allow_origin && !options.allow_origin(origin))
        return failure(WebSocketHandshakeErrorCode::forbidden_origin);

    Response response;
    response.status = 101;
    response.reason = "Switching Protocols";
    (void)response.headers.set("Upgrade", "websocket");
    (void)response.headers.set("Connection", "Upgrade");
    (void)response.headers.set("Sec-WebSocket-Accept", base64_digest(handshake_sha1(key)));
    if (selected_protocol)
        (void)response.headers.set("Sec-WebSocket-Protocol", *selected_protocol);
    return response;
}

} // namespace cx::http
