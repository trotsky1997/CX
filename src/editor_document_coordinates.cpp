// SPDX-License-Identifier: Apache-2.0
#include "editor_document_coordinates.hpp"
#include <limits>

namespace cx::editor {
namespace coordinate_detail {
struct Utf8Step {
    std::uint32_t codepoint = 0;
    std::size_t byte_len = 0;
};

bool is_ascii_alpha(char ch) {
    const auto uch = static_cast<unsigned char>(ch);
    return (uch >= 'A' && uch <= 'Z') || (uch >= 'a' && uch <= 'z');
}

char ascii_lower(char ch) {
    const auto uch = static_cast<unsigned char>(ch);
    if (uch >= 'A' && uch <= 'Z') {
        return static_cast<char>(uch - 'A' + 'a');
    }
    return ch;
}

int hex_value(char ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return 10 + (ch - 'a');
    }
    if (ch >= 'A' && ch <= 'F') {
        return 10 + (ch - 'A');
    }
    return -1;
}

bool iequals_ascii(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (ascii_lower(a[i]) != ascii_lower(b[i])) {
            return false;
        }
    }
    return true;
}

Utf8Step decode_utf8_at(std::string_view text, std::size_t pos) {
    if (pos >= text.size()) {
        throw RpcFault(-32602, "unexpected end of UTF-8 input");
    }
    const auto b0 = static_cast<unsigned char>(text[pos]);
    if (b0 <= 0x7Fu) {
        return {static_cast<std::uint32_t>(b0), 1u};
    }

    auto need_cont = [&](std::size_t offset, unsigned char min_b = 0x80u,
                         unsigned char max_b = 0xBFu) -> unsigned char {
        if (pos + offset >= text.size()) {
            throw RpcFault(-32602, "truncated UTF-8 sequence");
        }
        const auto bx = static_cast<unsigned char>(text[pos + offset]);
        if (bx < min_b || bx > max_b) {
            throw RpcFault(-32602, "invalid UTF-8 continuation byte");
        }
        return bx;
    };

    if (b0 >= 0xC2u && b0 <= 0xDFu) {
        const auto b1 = need_cont(1);
        const std::uint32_t cp = (static_cast<std::uint32_t>(b0 & 0x1Fu) << 6) |
                                 static_cast<std::uint32_t>(b1 & 0x3Fu);
        return {cp, 2u};
    }
    if (b0 == 0xE0u) {
        const auto b1 = need_cont(1, 0xA0u, 0xBFu);
        const auto b2 = need_cont(2);
        const std::uint32_t cp = (static_cast<std::uint32_t>(b0 & 0x0Fu) << 12) |
                                 (static_cast<std::uint32_t>(b1 & 0x3Fu) << 6) |
                                 static_cast<std::uint32_t>(b2 & 0x3Fu);
        return {cp, 3u};
    }
    if ((b0 >= 0xE1u && b0 <= 0xECu) || (b0 >= 0xEEu && b0 <= 0xEFu)) {
        const auto b1 = need_cont(1);
        const auto b2 = need_cont(2);
        const std::uint32_t cp = (static_cast<std::uint32_t>(b0 & 0x0Fu) << 12) |
                                 (static_cast<std::uint32_t>(b1 & 0x3Fu) << 6) |
                                 static_cast<std::uint32_t>(b2 & 0x3Fu);
        return {cp, 3u};
    }
    if (b0 == 0xEDu) {
        const auto b1 = need_cont(1, 0x80u, 0x9Fu);
        const auto b2 = need_cont(2);
        const std::uint32_t cp = (static_cast<std::uint32_t>(b0 & 0x0Fu) << 12) |
                                 (static_cast<std::uint32_t>(b1 & 0x3Fu) << 6) |
                                 static_cast<std::uint32_t>(b2 & 0x3Fu);
        return {cp, 3u};
    }
    if (b0 == 0xF0u) {
        const auto b1 = need_cont(1, 0x90u, 0xBFu);
        const auto b2 = need_cont(2);
        const auto b3 = need_cont(3);
        const std::uint32_t cp = (static_cast<std::uint32_t>(b0 & 0x07u) << 18) |
                                 (static_cast<std::uint32_t>(b1 & 0x3Fu) << 12) |
                                 (static_cast<std::uint32_t>(b2 & 0x3Fu) << 6) |
                                 static_cast<std::uint32_t>(b3 & 0x3Fu);
        return {cp, 4u};
    }
    if (b0 >= 0xF1u && b0 <= 0xF3u) {
        const auto b1 = need_cont(1);
        const auto b2 = need_cont(2);
        const auto b3 = need_cont(3);
        const std::uint32_t cp = (static_cast<std::uint32_t>(b0 & 0x07u) << 18) |
                                 (static_cast<std::uint32_t>(b1 & 0x3Fu) << 12) |
                                 (static_cast<std::uint32_t>(b2 & 0x3Fu) << 6) |
                                 static_cast<std::uint32_t>(b3 & 0x3Fu);
        return {cp, 4u};
    }
    if (b0 == 0xF4u) {
        const auto b1 = need_cont(1, 0x80u, 0x8Fu);
        const auto b2 = need_cont(2);
        const auto b3 = need_cont(3);
        const std::uint32_t cp = (static_cast<std::uint32_t>(b0 & 0x07u) << 18) |
                                 (static_cast<std::uint32_t>(b1 & 0x3Fu) << 12) |
                                 (static_cast<std::uint32_t>(b2 & 0x3Fu) << 6) |
                                 static_cast<std::uint32_t>(b3 & 0x3Fu);
        return {cp, 4u};
    }
    throw RpcFault(-32602, "invalid UTF-8 leading byte");
}

void validate_utf8(std::string_view text) {
    std::size_t pos = 0;
    while (pos < text.size()) {
        pos += decode_utf8_at(text, pos).byte_len;
    }
}

std::uint64_t utf16_length(std::string_view text) {
    std::uint64_t units = 0;
    for (std::size_t pos = 0; pos < text.size();) {
        const auto step = decode_utf8_at(text, pos);
        units += step.codepoint > 0xFFFFu ? 2 : 1;
        pos += step.byte_len;
    }
    return units;
}

std::uint64_t parse_nonneg_u64(const Json& value, const char* field_name) {
    if (value.is_number_unsigned()) {
        return value.get<std::uint64_t>();
    }
    if (value.is_number_integer()) {
        const auto signed_val = value.get<std::int64_t>();
        if (signed_val < 0) {
            throw RpcFault(-32602, string(field_name) + " must be non-negative");
        }
        return static_cast<std::uint64_t>(signed_val);
    }
    throw RpcFault(-32602, string(field_name) + " must be a non-negative integer");
}

std::int64_t parse_i64(const Json& value, const char* field_name) {
    if (value.is_number_unsigned()) {
        const auto uval = value.get<std::uint64_t>();
        if (uval > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
            throw RpcFault(-32602, string(field_name) + " integer overflow");
        }
        return static_cast<std::int64_t>(uval);
    }
    if (value.is_number_integer()) {
        return value.get<std::int64_t>();
    }
    throw RpcFault(-32602, string(field_name) + " must be an integer");
}

string percent_decode_uri_component(std::string_view input, bool reject_nul = true) {
    string out;
    out.reserve(input.size());
    for (std::size_t i = 0; i < input.size(); ++i) {
        if (input[i] == '%') {
            if (i + 2 >= input.size()) {
                throw RpcFault(-32602, "truncated percent-encoding in URI");
            }
            const int hi = hex_value(input[i + 1]);
            const int lo = hex_value(input[i + 2]);
            if (hi < 0 || lo < 0) {
                throw RpcFault(-32602, "invalid percent-encoding in URI");
            }
            const auto byte = static_cast<unsigned char>((hi << 4) | lo);
            if (reject_nul && byte == 0u) {
                throw RpcFault(-32602, "NUL byte in URI is not permitted");
            }
            out.push_back(static_cast<char>(byte));
            i += 2;
        } else {
            out.push_back(input[i]);
        }
    }
    validate_utf8(out);
    return out;
}

void append_percent_encoded_path(string& out, std::string_view decoded_path) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    for (std::size_t i = 0; i < decoded_path.size(); ++i) {
        const auto ch = static_cast<unsigned char>(decoded_path[i]);
        const bool is_drive_colon =
            (decoded_path[i] == ':') && (i == 2 && decoded_path[0] == '/' && is_ascii_alpha(decoded_path[1]));
        const bool unreserved = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
                                (ch >= '0' && ch <= '9') || ch == '-' || ch == '.' ||
                                ch == '_' || ch == '~' || ch == '/';
        if (unreserved || is_drive_colon) {
            out.push_back(static_cast<char>(ch));
        } else {
            out.push_back('%');
            out.push_back(kHex[(ch >> 4) & 0x0Fu]);
            out.push_back(kHex[ch & 0x0Fu]);
        }
    }
}

bool is_windows_drive_path(std::string_view p) {
    return p.size() >= 2 && is_ascii_alpha(p[0]) && p[1] == ':' &&
           (p.size() == 2 || p[2] == '/');
}

bool is_slashed_windows_drive(std::string_view p) {
    return p.size() >= 3 && p[0] == '/' && is_ascii_alpha(p[1]) && p[2] == ':' &&
           (p.size() == 3 || p[3] == '/');
}

bool is_file_uri(std::string_view uri) {
    return uri.size() >= 7 && iequals_ascii(uri.substr(0, 7), "file://");
}

Path file_uri_to_path(std::string_view uri) {
    if (!is_file_uri(uri)) {
        throw RpcFault(-32602, "expected file:// URI");
    }
    const std::string_view rest = uri.substr(7);
    const std::size_t slash_pos = rest.find('/');
    if (slash_pos == std::string_view::npos) {
        throw RpcFault(-32602, "malformed file:// URI");
    }
    const string authority = percent_decode_uri_component(rest.substr(0, slash_pos));
    string decoded_path = percent_decode_uri_component(rest.substr(slash_pos));

    if (authority.empty() || iequals_ascii(authority, "localhost")) {
        if (is_slashed_windows_drive(decoded_path)) {
            decoded_path.erase(0, 1);
        }
        return cx::path(decoded_path);
    }
    if (is_windows_drive_path(authority)) {
        return cx::path(authority + decoded_path);
    }
    return cx::path("//" + authority + decoded_path);
}

string normalize_uri_key(std::string_view uri) {
    if (!is_file_uri(uri)) {
        return string(uri);
    }
    const std::string_view rest = uri.substr(7);
    const std::size_t slash_pos = rest.find('/');
    if (slash_pos == std::string_view::npos) {
        return string(uri);
    }
    string authority = percent_decode_uri_component(rest.substr(0, slash_pos));
    string decoded_path = percent_decode_uri_component(rest.substr(slash_pos));

    for (char& ch : decoded_path) {
        if (ch == '\\') {
            ch = '/';
        }
    }

    if (is_windows_drive_path(authority)) {
        decoded_path = "/" + authority + decoded_path;
        authority.clear();
    } else if (iequals_ascii(authority, "localhost")) {
        authority.clear();
    } else {
        for (char& ch : authority) {
            ch = ascii_lower(ch);
        }
    }

    if (is_slashed_windows_drive(decoded_path)) {
        decoded_path[1] = ascii_lower(decoded_path[1]);
    }

    string out = "file://";
    if (!authority.empty()) {
        append_percent_encoded_path(out, authority);
    }
    append_percent_encoded_path(out, decoded_path);
    return out;
}

}
using namespace coordinate_detail;

string document_uri_key(const string& uri) { return normalize_uri_key(uri); }
Path document_file_path(const string& uri) { return file_uri_to_path(uri); }
std::size_t position_offset(const string& text, const Json& position) {
    if (!position.is_object() || !position.contains("line") || !position.contains("character")) {
        throw RpcFault(-32602, "position must be an object with line and character");
    }
    const std::uint64_t target_line = parse_nonneg_u64(position.at("line"), "position.line");
    const std::uint64_t target_char =
        parse_nonneg_u64(position.at("character"), "position.character");

    std::uint64_t cur_line = 0;
    std::uint64_t cur_utf16 = 0;
    bool found = false;
    std::size_t result_offset = 0;
    std::size_t pos = 0;

    while (pos < text.size()) {
        const char ch = text[pos];
        if (ch == '\r' || ch == '\n') {
            if (cur_line == target_line && !found) {
                if (target_char == cur_utf16) {
                    found = true;
                    result_offset = pos;
                } else {
                    throw RpcFault(-32602, "character offset out of range");
                }
            }
            if (ch == '\r' && pos + 1 < text.size() && text[pos + 1] == '\n') {
                pos += 2;
            } else {
                pos += 1;
            }
            ++cur_line;
            cur_utf16 = 0;
            continue;
        }

        const Utf8Step step = decode_utf8_at(text, pos);
        const std::uint64_t utf16_units = (step.codepoint > 0xFFFFu) ? 2u : 1u;

        if (cur_line == target_line && !found) {
            if (target_char == cur_utf16) {
                found = true;
                result_offset = pos;
            } else if (target_char < cur_utf16 + utf16_units) {
                throw RpcFault(-32602, "position splits a UTF-16 surrogate pair");
            }
        }

        pos += step.byte_len;
        cur_utf16 += utf16_units;
    }

    if (!found) {
        if (cur_line == target_line) {
            if (target_char == cur_utf16) {
                found = true;
                result_offset = pos;
            } else {
                throw RpcFault(-32602, "character offset out of range");
            }
        } else {
            throw RpcFault(-32602, "line out of range");
        }
    }

    return result_offset;
}

Json offset_position(const string& text, std::size_t byte_offset) {
    if (byte_offset > text.size()) {
        throw RpcFault(-32602, "byte offset out of range");
    }

    std::uint64_t cur_line = 0;
    std::uint64_t cur_utf16 = 0;
    bool found = false;
    std::uint64_t res_line = 0;
    std::uint64_t res_char = 0;
    std::size_t pos = 0;

    while (pos < text.size()) {
        if (pos == byte_offset && !found) {
            found = true;
            res_line = cur_line;
            res_char = cur_utf16;
        }

        const char ch = text[pos];
        if (ch == '\r') {
            if (pos + 1 < text.size() && text[pos + 1] == '\n') {
                if (byte_offset == pos + 1) {
                    throw RpcFault(-32602, "byte offset splits CRLF line ending");
                }
                pos += 2;
            } else {
                pos += 1;
            }
            ++cur_line;
            cur_utf16 = 0;
            continue;
        }
        if (ch == '\n') {
            pos += 1;
            ++cur_line;
            cur_utf16 = 0;
            continue;
        }

        const Utf8Step step = decode_utf8_at(text, pos);
        if (byte_offset > pos && byte_offset < pos + step.byte_len) {
            throw RpcFault(-32602, "byte offset splits UTF-8 code point");
        }
        pos += step.byte_len;
        cur_utf16 += (step.codepoint > 0xFFFFu) ? 2u : 1u;
    }

    if (!found && byte_offset == text.size()) {
        found = true;
        res_line = cur_line;
        res_char = cur_utf16;
    }

    return Json{{"line", res_line}, {"character", res_char}};
}

} // namespace cx::editor
