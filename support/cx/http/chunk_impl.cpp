// SPDX-License-Identifier: Apache-2.0

#include "cx/http/chunk.hpp"

#include <array>
#include <charconv>
#include <cstddef>
#include <expected>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

bool checked_size_add(std::size_t a, std::size_t b, std::size_t& out) noexcept {
    if (a > (std::numeric_limits<std::size_t>::max)() - b) {
        return false;
    }
    out = a + b;
    return true;
}

void append_text(std::vector<std::byte>& dst, std::string_view text) {
    for (char ch : text) {
        dst.push_back(static_cast<std::byte>(static_cast<unsigned char>(ch)));
    }
}

void append_bytes(std::vector<std::byte>& dst, std::span<const std::byte> data) {
    dst.insert(dst.end(), data.begin(), data.end());
}

bool is_tchar(unsigned char ch) noexcept {
    if ((ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z')) {
        return true;
    }
    switch (ch) {
    case '!':
    case '#':
    case '$':
    case '%':
    case '&':
    case '\'':
    case '*':
    case '+':
    case '-':
    case '.':
    case '^':
    case '_':
    case '`':
    case '|':
    case '~':
        return true;
    default:
        return false;
    }
}

bool is_valid_token(std::string_view name) noexcept {
    if (name.empty()) {
        return false;
    }
    for (char ch : name) {
        if (!is_tchar(static_cast<unsigned char>(ch))) {
            return false;
        }
    }
    return true;
}

unsigned char ascii_lower(unsigned char ch) noexcept {
    if (ch >= 'A' && ch <= 'Z') {
        return static_cast<unsigned char>(ch + ('a' - 'A'));
    }
    return ch;
}

bool ascii_iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (ascii_lower(static_cast<unsigned char>(a[i])) !=
            ascii_lower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

// Forbidden HTTP trailer field names per RFC 9110 Section 6.5.1 and RFC 7230 Section 4.1.2.
constexpr auto kForbiddenTrailers = std::to_array<std::string_view>({
    "transfer-encoding",
    "content-length",
    "trailer",
    "host",
    "connection",
    "keep-alive",
    "proxy-connection",
    "te",
    "upgrade",
    "content-encoding",
    "content-type",
    "content-range",
    "cache-control",
    "expect",
    "max-forwards",
    "pragma",
    "range",
    "if-match",
    "if-none-match",
    "if-modified-since",
    "if-unmodified-since",
    "if-range",
    "authorization",
    "proxy-authenticate",
    "proxy-authentication-info",
    "proxy-authorization",
    "www-authenticate",
    "authentication-info",
    "cookie",
    "set-cookie",
    "age",
    "date",
    "expires",
    "location",
    "retry-after",
    "vary",
    "warning",
});

bool is_forbidden_trailer_name(std::string_view name) noexcept {
    for (std::string_view forbidden : kForbiddenTrailers) {
        if (ascii_iequals(name, forbidden)) {
            return true;
        }
    }
    return false;
}

bool has_crlf_or_nul(std::string_view value) noexcept {
    for (char ch : value) {
        if (ch == '\r' || ch == '\n' || ch == '\0') {
            return true;
        }
    }
    return false;
}

cx::http::ChunkError map_header_error(cx::http::HeaderError err) noexcept {
    switch (err) {
    case cx::http::HeaderError::invalid_name:
        return cx::http::ChunkError::invalid_trailer_name;
    case cx::http::HeaderError::invalid_value:
        return cx::http::ChunkError::invalid_trailer_value;
    case cx::http::HeaderError::too_many_fields:
        return cx::http::ChunkError::too_many_trailers;
    case cx::http::HeaderError::too_many_bytes:
        return cx::http::ChunkError::trailers_too_large;
    }
    return cx::http::ChunkError::invalid_trailer_value;
}

} // namespace

namespace cx::http {

Result<std::vector<std::byte>, ChunkError> ChunkEncoder::write_chunk(std::span<const std::byte> data) {
    if (state_ == ChunkState::finished) {
        return std::unexpected(ChunkError::already_finished);
    }
    if (state_ == ChunkState::failed) {
        return std::unexpected(ChunkError::encoder_failed);
    }

    // Explicit empty-write semantics: do not emit "0\r\n", which terminates chunked framing.
    if (data.empty()) {
        return std::vector<std::byte>{};
    }

    const std::size_t n = data.size();
    if (chunk_count_ >= options_.max_chunks) {
        state_ = ChunkState::failed;
        return std::unexpected(ChunkError::too_many_chunks);
    }
    if (n > options_.max_chunk_bytes) {
        state_ = ChunkState::failed;
        return std::unexpected(ChunkError::chunk_too_large);
    }
    if (n > options_.max_payload_bytes || payload_bytes_ > options_.max_payload_bytes - n) {
        state_ = ChunkState::failed;
        return std::unexpected(ChunkError::payload_limit_exceeded);
    }

    std::array<char, 2 * sizeof(std::size_t) + 1> hex_buf{};
    const auto [ptr, ec] = std::to_chars(hex_buf.data(), hex_buf.data() + hex_buf.size(), n, 16);
    if (ec != std::errc{}) {
        state_ = ChunkState::failed;
        return std::unexpected(ChunkError::chunk_too_large);
    }
    const std::string_view hex_size(hex_buf.data(), static_cast<std::size_t>(ptr - hex_buf.data()));

    std::size_t encoded_len = 0;
    if (!checked_size_add(hex_size.size(), 2, encoded_len) ||
        !checked_size_add(encoded_len, n, encoded_len) ||
        !checked_size_add(encoded_len, 2, encoded_len)) {
        state_ = ChunkState::failed;
        return std::unexpected(ChunkError::output_limit_exceeded);
    }
    if (encoded_len > options_.max_encoded_bytes ||
        encoded_bytes_ > options_.max_encoded_bytes - encoded_len) {
        state_ = ChunkState::failed;
        return std::unexpected(ChunkError::output_limit_exceeded);
    }

    std::vector<std::byte> out;
    out.reserve(encoded_len);
    append_text(out, hex_size);
    append_text(out, "\r\n");
    append_bytes(out, data);
    append_text(out, "\r\n");

    ++chunk_count_;
    payload_bytes_ += n;
    encoded_bytes_ += encoded_len;
    return out;
}

Result<std::vector<std::byte>, ChunkError> ChunkEncoder::finish(Headers trailers) {
    if (state_ == ChunkState::finished) {
        return std::unexpected(ChunkError::already_finished);
    }
    if (state_ == ChunkState::failed) {
        return std::unexpected(ChunkError::encoder_failed);
    }

    Headers validated(HeaderOptions{
        .max_fields = options_.max_trailer_fields,
        .max_bytes = options_.max_trailer_bytes,
    });

    for (const Header& entry : trailers.entries()) {
        if (!is_valid_token(entry.name) || is_forbidden_trailer_name(entry.name)) {
            state_ = ChunkState::failed;
            return std::unexpected(ChunkError::invalid_trailer_name);
        }
        if (has_crlf_or_nul(entry.value)) {
            state_ = ChunkState::failed;
            return std::unexpected(ChunkError::invalid_trailer_value);
        }
        const Result<void, HeaderError> appended = validated.append(entry.name, entry.value);
        if (!appended.has_value()) {
            state_ = ChunkState::failed;
            return std::unexpected(map_header_error(appended.error()));
        }
    }

    // Terminal chunk "0\r\n" (3 bytes) + *(field-name ": " field-value "\r\n") + final "\r\n" (2 bytes).
    std::size_t encoded_len = 5;
    for (const Header& entry : validated.entries()) {
        std::size_t line_len = 0;
        if (!checked_size_add(entry.name.size(), 2, line_len) ||
            !checked_size_add(line_len, entry.value.size(), line_len) ||
            !checked_size_add(line_len, 2, line_len) ||
            !checked_size_add(encoded_len, line_len, encoded_len)) {
            state_ = ChunkState::failed;
            return std::unexpected(ChunkError::output_limit_exceeded);
        }
    }

    if (encoded_len > options_.max_encoded_bytes ||
        encoded_bytes_ > options_.max_encoded_bytes - encoded_len) {
        state_ = ChunkState::failed;
        return std::unexpected(ChunkError::output_limit_exceeded);
    }

    std::vector<std::byte> out;
    out.reserve(encoded_len);
    append_text(out, "0\r\n");
    for (const Header& entry : validated.entries()) {
        append_text(out, entry.name);
        append_text(out, ": ");
        append_text(out, entry.value);
        append_text(out, "\r\n");
    }
    append_text(out, "\r\n");

    encoded_bytes_ += encoded_len;
    state_ = ChunkState::finished;
    return out;
}

std::string_view to_string(ChunkError error) noexcept {
    switch (error) {
    case ChunkError::already_finished:
        return "chunk encoder already finished";
    case ChunkError::encoder_failed:
        return "chunk encoder in failed state";
    case ChunkError::chunk_too_large:
        return "chunk exceeds max_chunk_bytes";
    case ChunkError::payload_limit_exceeded:
        return "total payload exceeds max_payload_bytes";
    case ChunkError::output_limit_exceeded:
        return "total encoded output exceeds max_encoded_bytes";
    case ChunkError::too_many_chunks:
        return "chunk count exceeds max_chunks";
    case ChunkError::invalid_trailer_name:
        return "invalid or forbidden trailer field name";
    case ChunkError::invalid_trailer_value:
        return "invalid trailer field value";
    case ChunkError::too_many_trailers:
        return "trailer field count exceeds max_trailer_fields";
    case ChunkError::trailers_too_large:
        return "trailer byte size exceeds max_trailer_bytes";
    }
    return "unknown chunk error";
}

} // namespace cx::http
