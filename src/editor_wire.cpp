// SPDX-License-Identifier: Apache-2.0
#include "editor_protocol.hpp"

#include <algorithm>
#include <cstddef>
#include <ios>
#include <istream>
#include <limits>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>

namespace cx::editor {
namespace {

constexpr char ascii_lower(unsigned char ch) noexcept {
    return (ch >= 'A' && ch <= 'Z') ? static_cast<char>(ch + ('a' - 'A')) : static_cast<char>(ch);
}

string ascii_lowercase(std::string_view sv) {
    string out;
    out.reserve(sv.size());
    for (char ch : sv) {
        out.push_back(ascii_lower(static_cast<unsigned char>(ch)));
    }
    return out;
}

std::string_view trim_ows(std::string_view sv) noexcept {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t')) {
        sv.remove_suffix(1);
    }
    return sv;
}

bool is_header_token_char(unsigned char ch) noexcept {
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

bool is_header_value_char(unsigned char ch) noexcept {
    return ch == '\t' || (ch >= 0x20 && ch <= 0x7E);
}

bool read_header_line(
    std::istream& input,
    std::size_t& total_header_bytes,
    std::size_t max_header_bytes,
    string& out_line
) {
    out_line.clear();
    for (;;) {
        if (total_header_bytes > 0 && total_header_bytes >= max_header_bytes) {
            fail("editor.wire.header_too_large", "message header exceeds maximum allowed byte size");
        }

        char raw = '\0';
        if (!input.get(raw)) {
            if (input.bad()) {
                fail("editor.wire.read_failed", "stream error while reading message header");
            }
            if (input.eof() && total_header_bytes == 0) {
                return false;
            }
            if (input.eof()) {
                fail("editor.wire.incomplete_frame", "unexpected end of stream while reading message header");
            }
            fail("editor.wire.read_failed", "stream failure while reading message header");
        }

        if (total_header_bytes >= max_header_bytes) {
            fail("editor.wire.header_too_large", "message header exceeds maximum allowed byte size");
        }
        ++total_header_bytes;

        const auto byte = static_cast<unsigned char>(raw);
        if (byte == '\r') {
            if (total_header_bytes >= max_header_bytes) {
                fail("editor.wire.header_too_large", "message header exceeds maximum allowed byte size");
            }
            char next = '\0';
            if (!input.get(next)) {
                if (input.bad()) {
                    fail("editor.wire.read_failed", "stream error while reading CRLF header terminator");
                }
                if (input.eof()) {
                    fail("editor.wire.incomplete_frame", "unexpected end of stream after CR in message header");
                }
                fail("editor.wire.read_failed", "stream failure while reading CRLF header terminator");
            }
            ++total_header_bytes;
            if (static_cast<unsigned char>(next) != '\n') {
                fail("editor.wire.invalid_header_crlf", "CR in message header must be followed by LF");
            }
            return true;
        }

        if (byte == '\n') {
            fail("editor.wire.invalid_header_crlf", "LF in message header must be preceded by CR");
        }
        if (!is_header_value_char(byte)) {
            fail("editor.wire.invalid_header_ascii", "message header contains non-ASCII or disallowed control byte");
        }

        out_line.push_back(static_cast<char>(byte));
    }
}

std::size_t parse_content_length(std::string_view value) {
    if (value.empty()) {
        fail("editor.wire.invalid_content_length", "Content-Length header value is empty");
    }
    constexpr std::size_t kMaxSize = std::numeric_limits<std::size_t>::max();
    std::size_t parsed = 0;
    for (char ch : value) {
        if (ch < '0' || ch > '9') {
            fail("editor.wire.invalid_content_length", "Content-Length header must be an unsigned decimal integer");
        }
        const std::size_t digit = static_cast<std::size_t>(ch - '0');
        if (parsed > (kMaxSize - digit) / 10u) {
            fail("editor.wire.content_length_overflow", "Content-Length header overflows size_t");
        }
        parsed = parsed * 10u + digit;
    }
    return parsed;
}

void validate_content_type(std::string_view value) {
    const std::size_t semi = value.find(';');
    const std::string_view media_type_raw = trim_ows(semi == std::string_view::npos ? value : value.substr(0, semi));
    const string media_type = ascii_lowercase(media_type_raw);
    if (media_type != "application/vscode-jsonrpc" && media_type != "application/json") {
        fail("editor.wire.unsupported_content_type", "unsupported Content-Type media type");
    }

    if (semi == std::string_view::npos) {
        return;
    }

    bool saw_charset = false;
    std::size_t pos = semi + 1;
    while (pos <= value.size()) {
        const std::size_t next_semi = value.find(';', pos);
        const std::string_view part = trim_ows(
            next_semi == std::string_view::npos ? value.substr(pos) : value.substr(pos, next_semi - pos)
        );
        if (part.empty()) {
            fail("editor.wire.invalid_content_type", "Content-Type header contains an empty parameter");
        }
        const std::size_t eq = part.find('=');
        if (eq == std::string_view::npos || eq == 0) {
            fail("editor.wire.invalid_content_type", "Content-Type parameter must have name=value form");
        }
        const string param_name = ascii_lowercase(trim_ows(part.substr(0, eq)));
        std::string_view param_val_raw = trim_ows(part.substr(eq + 1));
        if (param_val_raw.size() >= 2 && param_val_raw.front() == '"' && param_val_raw.back() == '"') {
            param_val_raw = param_val_raw.substr(1, param_val_raw.size() - 2);
        }
        const string param_val = ascii_lowercase(param_val_raw);
        if (param_name == "charset") {
            if (saw_charset) {
                fail("editor.wire.invalid_content_type", "Content-Type header contains duplicate charset parameter");
            }
            saw_charset = true;
            if (param_val != "utf-8" && param_val != "utf8") {
                fail("editor.wire.unsupported_charset", "Content-Type charset must be utf-8");
            }
        } else {
            fail("editor.wire.unsupported_content_type", "Content-Type header contains unsupported parameter");
        }

        if (next_semi == std::string_view::npos) {
            break;
        }
        pos = next_semi + 1;
    }
}

string read_exact_payload(std::istream& input, std::size_t length) {
    string payload;
    if (length == 0) {
        return payload;
    }
    payload.resize(length);
    std::size_t offset = 0;
    const auto max_chunk = static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max());
    while (offset < length) {
        const std::size_t chunk = std::min(length - offset, max_chunk);
        input.read(payload.data() + offset, static_cast<std::streamsize>(chunk));
        const std::streamsize got = input.gcount();
        if (got > 0) {
            offset += static_cast<std::size_t>(got);
        }
        if (offset < length) {
            if (input.bad()) {
                fail("editor.wire.read_failed", "stream error while reading message payload");
            }
            if (input.eof()) {
                fail("editor.wire.incomplete_frame", "unexpected end of stream while reading message payload");
            }
            if (input.fail() || got <= 0) {
                fail("editor.wire.read_failed", "stream failure while reading message payload");
            }
        }
    }
    return payload;
}

} // namespace

std::optional<Json> read_message(std::istream& input, WireOptions options) {
    std::size_t total_header_bytes = 0;
    std::optional<std::size_t> content_length;
    bool saw_content_type = false;
    string line;

    for (;;) {
        if (!read_header_line(input, total_header_bytes, options.max_header_bytes, line)) {
            return std::nullopt;
        }
        if (line.empty()) {
            break;
        }

        const std::size_t colon = line.find(':');
        if (colon == string::npos || colon == 0) {
            fail("editor.wire.malformed_header", "header line must contain a non-empty name and ':' separator");
        }
        const std::string_view raw_name(line.data(), colon);
        for (char ch : raw_name) {
            if (!is_header_token_char(static_cast<unsigned char>(ch))) {
                fail("editor.wire.malformed_header", "header field name contains invalid token character");
            }
        }

        const string name = ascii_lowercase(raw_name);
        const std::string_view value = trim_ows(std::string_view(line).substr(colon + 1));

        if (name == "content-length") {
            if (content_length.has_value()) {
                fail("editor.wire.duplicate_content_length", "duplicate Content-Length header");
            }
            const std::size_t parsed = parse_content_length(value);
            if (parsed > options.max_message_bytes) {
                fail("editor.wire.message_too_large", "Content-Length exceeds maximum allowed message byte size");
            }
            content_length = parsed;
        } else if (name == "content-type") {
            if (saw_content_type) {
                fail("editor.wire.duplicate_content_type", "duplicate Content-Type header");
            }
            validate_content_type(value);
            saw_content_type = true;
        } else {
            // Unknown well-formed ASCII headers are explicitly ignored after syntax and byte-budget checks
            // to preserve LSP/DAP forward compatibility while rejecting malformed framing.
        }
    }

    if (!content_length.has_value()) {
        fail("editor.wire.missing_content_length", "missing required Content-Length header");
    }
    if (*content_length > options.max_message_bytes) {
        fail("editor.wire.message_too_large", "Content-Length exceeds maximum allowed message byte size");
    }

    const string payload = read_exact_payload(input, *content_length);
    if (payload.empty()) {
        fail("editor.wire.invalid_json", "message payload is empty");
    }

    try {
        return std::optional<Json>{std::in_place, Json::parse(payload)};
    } catch (const Json::exception& err) {
        fail("editor.wire.invalid_json", string("failed to parse UTF-8 JSON payload: ") + err.what());
    }
}

void write_message(std::ostream& output, const Json& message, WireOptions options) {
    string payload;
    try {
        payload = message.dump();
    } catch (const Json::exception& err) {
        fail("editor.wire.invalid_json", string("failed to serialize JSON payload: ") + err.what());
    }

    if (payload.size() > options.max_message_bytes) {
        fail("editor.wire.message_too_large", "serialized message payload exceeds maximum allowed byte size");
    }

    string header = "Content-Length: ";
    header += std::to_string(payload.size());
    header += "\r\n\r\n";
    if (header.size() > options.max_header_bytes) {
        fail("editor.wire.header_too_large", "generated message header exceeds maximum allowed byte size");
    }

    if (header.size() > std::numeric_limits<std::size_t>::max() - payload.size()) {
        fail("editor.wire.message_too_large", "framed message size overflows size_t");
    }
    const std::size_t total_size = header.size() + payload.size();
    if (total_size > static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max())) {
        fail("editor.wire.message_too_large", "framed message size exceeds streamsize limit");
    }

    if (!output.good()) {
        fail("editor.wire.write_failed", "output stream is not in a writable state");
    }

    string frame;
    frame.reserve(total_size);
    frame += header;
    frame += payload;

    output.write(frame.data(), static_cast<std::streamsize>(frame.size()));
    if (!output) {
        fail("editor.wire.write_failed", "failed to write framed message");
    }
    output.flush();
    if (!output) {
        fail("editor.wire.flush_failed", "failed to flush framed message");
    }
}

} // namespace cx::editor
