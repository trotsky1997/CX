// SPDX-License-Identifier: Apache-2.0

#include "cx/http/media.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::http {
namespace {

[[nodiscard]] constexpr bool is_ascii_alpha(unsigned char c) noexcept {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

[[nodiscard]] constexpr bool is_ascii_digit(unsigned char c) noexcept {
    return c >= '0' && c <= '9';
}

[[nodiscard]] constexpr bool is_ascii_alnum(unsigned char c) noexcept {
    return is_ascii_alpha(c) || is_ascii_digit(c);
}

[[nodiscard]] constexpr bool is_hex_digit(unsigned char c) noexcept {
    return is_ascii_digit(c) || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f');
}

[[nodiscard]] constexpr unsigned char hex_value(unsigned char c) noexcept {
    if (c >= '0' && c <= '9') {
        return static_cast<unsigned char>(c - '0');
    }
    if (c >= 'A' && c <= 'F') {
        return static_cast<unsigned char>(10 + (c - 'A'));
    }
    return static_cast<unsigned char>(10 + (c - 'a'));
}

[[nodiscard]] constexpr char to_hex_upper(unsigned char nibble) noexcept {
    return static_cast<char>(nibble < 10 ? ('0' + nibble) : ('A' + (nibble - 10)));
}

[[nodiscard]] constexpr char to_ascii_lower(unsigned char c) noexcept {
    if (c >= 'A' && c <= 'Z') {
        return static_cast<char>(c - 'A' + 'a');
    }
    return static_cast<char>(c);
}

[[nodiscard]] bool ascii_iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (to_ascii_lower(static_cast<unsigned char>(a[i])) !=
            to_ascii_lower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] std::string ascii_lower_copy(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char ch : s) {
        out.push_back(to_ascii_lower(static_cast<unsigned char>(ch)));
    }
    return out;
}

[[nodiscard]] constexpr bool is_ows(unsigned char c) noexcept {
    return c == ' ' || c == '\t';
}

[[nodiscard]] constexpr bool is_disallowed_control(unsigned char c, bool allow_htab) noexcept {
    if (c == '\t') {
        return !allow_htab;
    }
    return c < 0x20 || c == 0x7F;
}

[[nodiscard]] constexpr bool is_tchar(unsigned char c) noexcept {
    if (is_ascii_alnum(c)) {
        return true;
    }
    switch (c) {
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

[[nodiscard]] constexpr bool is_attr_char(unsigned char c) noexcept {
    return is_tchar(c) && c != '*' && c != '\'' && c != '%';
}

[[nodiscard]] constexpr bool is_mime_charset_char(unsigned char c) noexcept {
    if (is_ascii_alnum(c)) {
        return true;
    }
    switch (c) {
        case '!':
        case '#':
        case '$':
        case '%':
        case '&':
        case '+':
        case '-':
        case '^':
        case '_':
        case '`':
        case '{':
        case '}':
        case '~':
            return true;
        default:
            return false;
    }
}

[[nodiscard]] bool is_valid_token(std::string_view s) noexcept {
    if (s.empty()) {
        return false;
    }
    for (char ch : s) {
        if (!is_tchar(static_cast<unsigned char>(ch))) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] bool is_valid_ascii_field_value(std::string_view s, bool allow_htab) noexcept {
    for (char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        if (c >= 0x80 || is_disallowed_control(c, allow_htab)) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] std::optional<std::size_t> find_disallowed_control(
    std::string_view s, bool allow_htab) noexcept {
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (is_disallowed_control(static_cast<unsigned char>(s[i]), allow_htab)) {
            return i;
        }
    }
    return std::nullopt;
}

// Validates strict RFC 3629 UTF-8 byte sequences (no overlongs, surrogates, or > U+10FFFF).
[[nodiscard]] std::optional<std::size_t> find_invalid_utf8(std::string_view s) noexcept {
    std::size_t i = 0;
    while (i < s.size()) {
        const auto b0 = static_cast<unsigned char>(s[i]);
        if (b0 <= 0x7F) {
            ++i;
            continue;
        }
        if (b0 >= 0xC2 && b0 <= 0xDF) {
            if (i + 1 >= s.size()) {
                return i;
            }
            const auto b1 = static_cast<unsigned char>(s[i + 1]);
            if (b1 < 0x80 || b1 > 0xBF) {
                return i;
            }
            i += 2;
            continue;
        }
        if (b0 == 0xE0) {
            if (i + 2 >= s.size()) {
                return i;
            }
            const auto b1 = static_cast<unsigned char>(s[i + 1]);
            const auto b2 = static_cast<unsigned char>(s[i + 2]);
            if (b1 < 0xA0 || b1 > 0xBF || b2 < 0x80 || b2 > 0xBF) {
                return i;
            }
            i += 3;
            continue;
        }
        if ((b0 >= 0xE1 && b0 <= 0xEC) || (b0 >= 0xEE && b0 <= 0xEF)) {
            if (i + 2 >= s.size()) {
                return i;
            }
            const auto b1 = static_cast<unsigned char>(s[i + 1]);
            const auto b2 = static_cast<unsigned char>(s[i + 2]);
            if (b1 < 0x80 || b1 > 0xBF || b2 < 0x80 || b2 > 0xBF) {
                return i;
            }
            i += 3;
            continue;
        }
        if (b0 == 0xED) {
            if (i + 2 >= s.size()) {
                return i;
            }
            const auto b1 = static_cast<unsigned char>(s[i + 1]);
            const auto b2 = static_cast<unsigned char>(s[i + 2]);
            if (b1 < 0x80 || b1 > 0x9F || b2 < 0x80 || b2 > 0xBF) {
                return i;
            }
            i += 3;
            continue;
        }
        if (b0 == 0xF0) {
            if (i + 3 >= s.size()) {
                return i;
            }
            const auto b1 = static_cast<unsigned char>(s[i + 1]);
            const auto b2 = static_cast<unsigned char>(s[i + 2]);
            const auto b3 = static_cast<unsigned char>(s[i + 3]);
            if (b1 < 0x90 || b1 > 0xBF || b2 < 0x80 || b2 > 0xBF || b3 < 0x80 || b3 > 0xBF) {
                return i;
            }
            i += 4;
            continue;
        }
        if (b0 >= 0xF1 && b0 <= 0xF3) {
            if (i + 3 >= s.size()) {
                return i;
            }
            const auto b1 = static_cast<unsigned char>(s[i + 1]);
            const auto b2 = static_cast<unsigned char>(s[i + 2]);
            const auto b3 = static_cast<unsigned char>(s[i + 3]);
            if (b1 < 0x80 || b1 > 0xBF || b2 < 0x80 || b2 > 0xBF || b3 < 0x80 || b3 > 0xBF) {
                return i;
            }
            i += 4;
            continue;
        }
        if (b0 == 0xF4) {
            if (i + 3 >= s.size()) {
                return i;
            }
            const auto b1 = static_cast<unsigned char>(s[i + 1]);
            const auto b2 = static_cast<unsigned char>(s[i + 2]);
            const auto b3 = static_cast<unsigned char>(s[i + 3]);
            if (b1 < 0x80 || b1 > 0x8F || b2 < 0x80 || b2 > 0xBF || b3 < 0x80 || b3 > 0xBF) {
                return i;
            }
            i += 4;
            continue;
        }
        return i;
    }
    return std::nullopt;
}

[[nodiscard]] bool is_valid_language_tag(std::string_view lang) noexcept {
    if (lang.empty()) {
        return false;
    }
    std::size_t pos = 0;
    std::size_t subtag_index = 0;
    bool single_prefix_tag = false;
    while (pos <= lang.size()) {
        const std::size_t dash = lang.find('-', pos);
        const std::size_t len = (dash == std::string_view::npos) ? (lang.size() - pos) : (dash - pos);
        if (len == 0 || len > 8) {
            return false;
        }
        bool all_alpha = true;
        for (std::size_t i = 0; i < len; ++i) {
            const auto c = static_cast<unsigned char>(lang[pos + i]);
            if (!is_ascii_alnum(c)) {
                return false;
            }
            if (!is_ascii_alpha(c)) {
                all_alpha = false;
            }
        }
        if (subtag_index == 0) {
            if (!all_alpha) {
                return false;
            }
            if (len == 1) {
                const char lower = to_ascii_lower(static_cast<unsigned char>(lang[pos]));
                if (lower != 'i' && lower != 'x') {
                    return false;
                }
                single_prefix_tag = true;
            }
        }
        ++subtag_index;
        if (dash == std::string_view::npos) {
            break;
        }
        pos = dash + 1;
    }
    return !(single_prefix_tag && subtag_index < 2);
}

void skip_ows(std::string_view input, std::size_t& pos, std::size_t end) noexcept {
    while (pos < end && is_ows(static_cast<unsigned char>(input[pos]))) {
        ++pos;
    }
}

[[nodiscard]] std::string_view scan_token(
    std::string_view input, std::size_t& pos, std::size_t end) noexcept {
    const std::size_t start = pos;
    while (pos < end && is_tchar(static_cast<unsigned char>(input[pos]))) {
        ++pos;
    }
    return input.substr(start, pos - start);
}

[[nodiscard]] Result<std::string, MediaError> parse_quoted_string(
    std::string_view input, std::size_t& pos, std::size_t end, bool allow_htab) {
    const std::size_t open_quote = pos++;
    std::string out;
    while (pos < end) {
        const auto c = static_cast<unsigned char>(input[pos]);
        if (c == '"') {
            ++pos;
            return out;
        }
        if (c == '\\') {
            ++pos;
            if (pos >= end) {
                return std::unexpected(MediaError{MediaErrorCode::unterminated_quoted_string, open_quote});
            }
            const auto next = static_cast<unsigned char>(input[pos]);
            if (is_disallowed_control(next, allow_htab)) {
                return std::unexpected(MediaError{MediaErrorCode::control_char, pos});
            }
            if (next >= 0x80) {
                return std::unexpected(MediaError{MediaErrorCode::invalid_quoted_string, pos});
            }
            out.push_back(static_cast<char>(next));
            ++pos;
            continue;
        }
        if (is_disallowed_control(c, allow_htab)) {
            return std::unexpected(MediaError{MediaErrorCode::control_char, pos});
        }
        if (c >= 0x80) {
            return std::unexpected(MediaError{MediaErrorCode::invalid_quoted_string, pos});
        }
        out.push_back(static_cast<char>(c));
        ++pos;
    }
    return std::unexpected(MediaError{MediaErrorCode::unterminated_quoted_string, open_quote});
}

struct DecodedExtValue {
    std::string value;
    std::optional<std::string> language;
};

[[nodiscard]] Result<DecodedExtValue, MediaError> decode_ext_value(
    std::string_view input, std::size_t start, std::size_t end) {
    const std::size_t tick1 = input.find('\'', start);
    if (tick1 == std::string_view::npos || tick1 >= end) {
        return std::unexpected(MediaError{MediaErrorCode::invalid_ext_value, start});
    }
    const std::string_view charset = input.substr(start, tick1 - start);
    if (charset.empty()) {
        return std::unexpected(MediaError{MediaErrorCode::invalid_ext_value, start});
    }
    for (std::size_t i = 0; i < charset.size(); ++i) {
        if (!is_mime_charset_char(static_cast<unsigned char>(charset[i]))) {
            return std::unexpected(MediaError{MediaErrorCode::invalid_ext_value, start + i});
        }
    }
    if (!ascii_iequals(charset, "utf-8")) {
        return std::unexpected(MediaError{MediaErrorCode::unsupported_charset, start});
    }

    const std::size_t lang_start = tick1 + 1;
    const std::size_t tick2 = input.find('\'', lang_start);
    if (tick2 == std::string_view::npos || tick2 >= end) {
        return std::unexpected(MediaError{MediaErrorCode::invalid_ext_value, lang_start});
    }
    const std::string_view lang = input.substr(lang_start, tick2 - lang_start);
    if (!lang.empty() && !is_valid_language_tag(lang)) {
        return std::unexpected(MediaError{MediaErrorCode::invalid_ext_value, lang_start});
    }

    const std::size_t chars_start = tick2 + 1;
    std::string decoded;
    decoded.reserve(end - chars_start);
    std::vector<std::size_t> input_offsets;
    input_offsets.reserve(end - chars_start);

    std::size_t pos = chars_start;
    while (pos < end) {
        const auto c = static_cast<unsigned char>(input[pos]);
        if (c == '%') {
            if (pos + 2 >= end ||
                !is_hex_digit(static_cast<unsigned char>(input[pos + 1])) ||
                !is_hex_digit(static_cast<unsigned char>(input[pos + 2]))) {
                return std::unexpected(MediaError{MediaErrorCode::invalid_percent_encoding, pos});
            }
            const unsigned char byte = static_cast<unsigned char>(
                (hex_value(static_cast<unsigned char>(input[pos + 1])) << 4) |
                hex_value(static_cast<unsigned char>(input[pos + 2])));
            if (byte < 0x20 || byte == 0x7F) {
                return std::unexpected(MediaError{MediaErrorCode::control_char, pos});
            }
            decoded.push_back(static_cast<char>(byte));
            input_offsets.push_back(pos);
            pos += 3;
            continue;
        }
        if (!is_attr_char(c)) {
            return std::unexpected(MediaError{MediaErrorCode::invalid_ext_value, pos});
        }
        decoded.push_back(static_cast<char>(c));
        input_offsets.push_back(pos);
        ++pos;
    }

    if (const auto err = find_invalid_utf8(decoded)) {
        return std::unexpected(MediaError{MediaErrorCode::invalid_utf8, input_offsets[*err]});
    }

    DecodedExtValue result;
    result.value = std::move(decoded);
    if (!lang.empty()) {
        result.language = std::string(lang);
    }
    return result;
}

template <typename ParamT>
[[nodiscard]] bool same_parameter_payload(const ParamT& a, const ParamT& b) noexcept {
    if constexpr (requires { a.language; a.is_ext; }) {
        return a.value == b.value && a.language == b.language && a.is_ext == b.is_ext;
    } else {
        return a.value == b.value;
    }
}

template <typename ParamT>
[[nodiscard]] Result<void, MediaError> apply_duplicate_policy(
    std::vector<ParamT>& params,
    ParamT item,
    DuplicateParameterPolicy policy,
    std::size_t error_offset) {
    if (policy == DuplicateParameterPolicy::preserve_all) {
        params.push_back(std::move(item));
        return {};
    }
    const auto it = std::find_if(params.begin(), params.end(), [&](const ParamT& existing) {
        return existing.name == item.name;
    });
    if (it == params.end()) {
        params.push_back(std::move(item));
        return {};
    }
    switch (policy) {
        case DuplicateParameterPolicy::reject:
            return std::unexpected(MediaError{MediaErrorCode::duplicate_parameter, error_offset});
        case DuplicateParameterPolicy::reject_conflicts:
            if (!same_parameter_payload(*it, item)) {
                return std::unexpected(MediaError{MediaErrorCode::duplicate_parameter, error_offset});
            }
            return {};
        case DuplicateParameterPolicy::keep_first:
            return {};
        case DuplicateParameterPolicy::keep_last:
            *it = std::move(item);
            return {};
        case DuplicateParameterPolicy::preserve_all:
            params.push_back(std::move(item));
            return {};
    }
    return {};
}

template <typename ParamT>
[[nodiscard]] std::optional<std::string_view> find_first_param(
    std::span<const ParamT> params, std::string_view name) noexcept {
    for (const auto& p : params) {
        if (ascii_iequals(p.name, name)) {
            return p.value;
        }
    }
    return std::nullopt;
}

template <typename ParamT>
[[nodiscard]] std::vector<std::string_view> find_all_params(
    std::span<const ParamT> params, std::string_view name) {
    std::vector<std::string_view> out;
    for (const auto& p : params) {
        if (ascii_iequals(p.name, name)) {
            out.emplace_back(p.value);
        }
    }
    return out;
}

template <typename ParamT>
std::size_t erase_params_by_name(std::vector<ParamT>& params, std::string_view name) {
    const auto old_size = params.size();
    params.erase(
        std::remove_if(params.begin(), params.end(), [&](const ParamT& p) {
            return ascii_iequals(p.name, name);
        }),
        params.end());
    return old_size - params.size();
}

enum class ExtParamMode {
    ignore_as_regular,
    decode_utf8,
    reject_unsupported,
};

struct CommonParseConfig {
    std::size_t max_bytes = 8192;
    std::size_t max_params = 32;
    DuplicateParameterPolicy duplicate_policy = DuplicateParameterPolicy::reject;
    bool allow_empty_parameters = true;
    bool allow_whitespace_around_equals = false;
    bool allow_htab = true;
    ExtParamMode filename_star_mode = ExtParamMode::ignore_as_regular;
    ExtParamMode other_ext_mode = ExtParamMode::ignore_as_regular;
};

[[nodiscard]] Result<std::pair<std::size_t, std::size_t>, MediaError> prepare_field_bounds(
    std::string_view input, std::size_t max_bytes, bool allow_htab) noexcept {
    if (input.size() > max_bytes) {
        return std::unexpected(MediaError{MediaErrorCode::too_many_bytes, max_bytes});
    }
    if (const auto ctl = find_disallowed_control(input, allow_htab)) {
        return std::unexpected(MediaError{MediaErrorCode::control_char, *ctl});
    }
    std::size_t start = 0;
    std::size_t end = input.size();
    skip_ows(input, start, end);
    while (end > start && is_ows(static_cast<unsigned char>(input[end - 1]))) {
        --end;
    }
    if (start == end) {
        return std::unexpected(MediaError{MediaErrorCode::empty_input, start});
    }
    return std::pair{start, end};
}

[[nodiscard]] Result<std::vector<DispositionParameter>, MediaError> parse_parameter_list(
    std::string_view input,
    std::size_t pos,
    std::size_t end,
    const CommonParseConfig& config) {
    std::vector<DispositionParameter> params;
    std::size_t parsed_count = 0;

    skip_ows(input, pos, end);
    while (pos < end) {
        if (input[pos] != ';') {
            return std::unexpected(MediaError{MediaErrorCode::invalid_parameter, pos});
        }
        ++pos;
        skip_ows(input, pos, end);
        if (pos == end || input[pos] == ';') {
            if (!config.allow_empty_parameters) {
                return std::unexpected(MediaError{MediaErrorCode::invalid_parameter, pos});
            }
            continue;
        }
        if (parsed_count >= config.max_params) {
            return std::unexpected(MediaError{MediaErrorCode::too_many_params, pos});
        }

        const std::size_t name_start = pos;
        const std::string_view raw_name = scan_token(input, pos, end);
        if (raw_name.empty()) {
            return std::unexpected(MediaError{MediaErrorCode::invalid_parameter, name_start});
        }
        std::string lower_name = ascii_lower_copy(raw_name);

        if (config.allow_whitespace_around_equals) {
            skip_ows(input, pos, end);
        }
        if (pos >= end || input[pos] != '=') {
            return std::unexpected(MediaError{MediaErrorCode::invalid_parameter, pos});
        }
        ++pos;
        if (config.allow_whitespace_around_equals) {
            skip_ows(input, pos, end);
        }
        if (pos >= end) {
            return std::unexpected(MediaError{MediaErrorCode::invalid_parameter, pos});
        }

        DispositionParameter entry;
        entry.name = std::move(lower_name);

        ExtParamMode ext_mode = ExtParamMode::ignore_as_regular;
        if (entry.name.ends_with('*')) {
            ext_mode = (entry.name == "filename*")
                ? config.filename_star_mode
                : config.other_ext_mode;
        }

        if (ext_mode == ExtParamMode::reject_unsupported) {
            return std::unexpected(MediaError{MediaErrorCode::unsupported_ext_param, name_start});
        }
        if (ext_mode == ExtParamMode::decode_utf8) {
            std::size_t val_end = pos;
            while (val_end < end && input[val_end] != ';') {
                ++val_end;
            }
            while (val_end > pos && is_ows(static_cast<unsigned char>(input[val_end - 1]))) {
                --val_end;
            }
            auto decoded = decode_ext_value(input, pos, val_end);
            if (!decoded) {
                return std::unexpected(decoded.error());
            }
            entry.value = std::move(decoded->value);
            entry.language = std::move(decoded->language);
            entry.is_ext = true;
            pos = val_end;
        } else if (input[pos] == '"') {
            auto quoted = parse_quoted_string(input, pos, end, config.allow_htab);
            if (!quoted) {
                return std::unexpected(quoted.error());
            }
            entry.value = std::move(*quoted);
        } else {
            const std::size_t val_start = pos;
            const std::string_view token = scan_token(input, pos, end);
            if (token.empty()) {
                return std::unexpected(MediaError{MediaErrorCode::invalid_token, val_start});
            }
            entry.value = std::string(token);
        }

        ++parsed_count;
        auto inserted = apply_duplicate_policy(params, std::move(entry), config.duplicate_policy, name_start);
        if (!inserted) {
            return std::unexpected(inserted.error());
        }
        skip_ows(input, pos, end);
    }
    return params;
}

[[nodiscard]] Result<void, MediaError> append_bounded(
    std::string& out, std::string_view chunk, std::size_t max_bytes) {
    if (chunk.size() > max_bytes || out.size() > max_bytes - chunk.size()) {
        return std::unexpected(MediaError{MediaErrorCode::too_many_bytes, max_bytes});
    }
    out.append(chunk);
    return {};
}

[[nodiscard]] Result<void, MediaError> append_formatted_regular_value(
    std::string& out,
    std::string_view value,
    bool force_quote,
    const MediaFormatOptions& options) {
    if (!is_valid_ascii_field_value(value, options.allow_htab)) {
        return std::unexpected(MediaError{MediaErrorCode::unserializable_value, 0});
    }
    if (!force_quote && is_valid_token(value)) {
        return append_bounded(out, value, options.max_bytes);
    }
    if (auto ok = append_bounded(out, "\"", options.max_bytes); !ok) {
        return ok;
    }
    for (char ch : value) {
        if (ch == '\\' || ch == '"') {
            char esc[2] = {'\\', ch};
            if (auto ok = append_bounded(out, std::string_view(esc, 2), options.max_bytes); !ok) {
                return ok;
            }
        } else {
            if (auto ok = append_bounded(out, std::string_view(&ch, 1), options.max_bytes); !ok) {
                return ok;
            }
        }
    }
    return append_bounded(out, "\"", options.max_bytes);
}

[[nodiscard]] Result<void, MediaError> append_formatted_ext_value(
    std::string& out,
    std::string_view value,
    const std::optional<std::string>& language,
    const MediaFormatOptions& options) {
    if (find_disallowed_control(value, false).has_value() || find_invalid_utf8(value).has_value()) {
        return std::unexpected(MediaError{MediaErrorCode::unserializable_value, 0});
    }
    if (language.has_value() && !language->empty() && !is_valid_language_tag(*language)) {
        return std::unexpected(MediaError{MediaErrorCode::unserializable_value, 0});
    }
    if (auto ok = append_bounded(out, "utf-8'", options.max_bytes); !ok) {
        return ok;
    }
    if (language.has_value() && !language->empty()) {
        if (auto ok = append_bounded(out, *language, options.max_bytes); !ok) {
            return ok;
        }
    }
    if (auto ok = append_bounded(out, "'", options.max_bytes); !ok) {
        return ok;
    }
    for (char ch : value) {
        const auto b = static_cast<unsigned char>(ch);
        if (is_attr_char(b)) {
            if (auto ok = append_bounded(out, std::string_view(&ch, 1), options.max_bytes); !ok) {
                return ok;
            }
        } else {
            char pct[3] = {
                '%',
                to_hex_upper(static_cast<unsigned char>(b >> 4)),
                to_hex_upper(static_cast<unsigned char>(b & 0x0F)),
            };
            if (auto ok = append_bounded(out, std::string_view(pct, 3), options.max_bytes); !ok) {
                return ok;
            }
        }
    }
    return {};
}

} // namespace

std::string_view to_string(MediaErrorCode code) noexcept {
    switch (code) {
        case MediaErrorCode::empty_input:
            return "empty_input";
        case MediaErrorCode::too_many_bytes:
            return "too_many_bytes";
        case MediaErrorCode::too_many_params:
            return "too_many_params";
        case MediaErrorCode::control_char:
            return "control_char";
        case MediaErrorCode::invalid_token:
            return "invalid_token";
        case MediaErrorCode::invalid_quoted_string:
            return "invalid_quoted_string";
        case MediaErrorCode::unterminated_quoted_string:
            return "unterminated_quoted_string";
        case MediaErrorCode::invalid_media_type:
            return "invalid_media_type";
        case MediaErrorCode::invalid_disposition_type:
            return "invalid_disposition_type";
        case MediaErrorCode::invalid_parameter:
            return "invalid_parameter";
        case MediaErrorCode::duplicate_parameter:
            return "duplicate_parameter";
        case MediaErrorCode::invalid_ext_value:
            return "invalid_ext_value";
        case MediaErrorCode::unsupported_ext_param:
            return "unsupported_ext_param";
        case MediaErrorCode::unsupported_charset:
            return "unsupported_charset";
        case MediaErrorCode::invalid_percent_encoding:
            return "invalid_percent_encoding";
        case MediaErrorCode::invalid_utf8:
            return "invalid_utf8";
        case MediaErrorCode::unserializable_value:
            return "unserializable_value";
    }
    return "unknown";
}

Result<MediaType, MediaError> MediaType::parse(
    std::string_view input, MediaParseOptions options) {
    auto bounds = prepare_field_bounds(input, options.max_bytes, options.allow_htab);
    if (!bounds) {
        return std::unexpected(bounds.error());
    }
    std::size_t pos = bounds->first;
    const std::size_t end = bounds->second;

    const std::string_view raw_type = scan_token(input, pos, end);
    if (raw_type.empty()) {
        return std::unexpected(MediaError{MediaErrorCode::invalid_media_type, pos});
    }
    if (pos >= end || input[pos] != '/') {
        return std::unexpected(MediaError{MediaErrorCode::invalid_media_type, pos});
    }
    ++pos;

    const std::string_view raw_subtype = scan_token(input, pos, end);
    if (raw_subtype.empty()) {
        return std::unexpected(MediaError{MediaErrorCode::invalid_media_type, pos});
    }

    CommonParseConfig config{
        .max_bytes = options.max_bytes,
        .max_params = options.max_params,
        .duplicate_policy = options.duplicate_policy,
        .allow_empty_parameters = options.allow_empty_parameters,
        .allow_whitespace_around_equals = options.allow_whitespace_around_equals,
        .allow_htab = options.allow_htab,
        .filename_star_mode = options.decode_ext_params
            ? ExtParamMode::decode_utf8
            : ExtParamMode::ignore_as_regular,
        .other_ext_mode = options.decode_ext_params
            ? ExtParamMode::decode_utf8
            : ExtParamMode::ignore_as_regular,
    };

    auto parsed_params = parse_parameter_list(input, pos, end, config);
    if (!parsed_params) {
        return std::unexpected(parsed_params.error());
    }

    MediaType out;
    out.type_ = ascii_lower_copy(raw_type);
    out.subtype_ = ascii_lower_copy(raw_subtype);
    out.parameters_.reserve(parsed_params->size());
    for (auto& p : *parsed_params) {
        out.parameters_.push_back(MediaParameter{std::move(p.name), std::move(p.value)});
    }
    return out;
}

Result<MediaType, MediaError> MediaType::make(
    std::string_view type,
    std::string_view subtype,
    std::span<const MediaParameter> parameters,
    MediaParseOptions options) {
    MediaType out;
    if (auto ok = out.set_type(type); !ok) {
        return std::unexpected(ok.error());
    }
    if (auto ok = out.set_subtype(subtype); !ok) {
        return std::unexpected(ok.error());
    }
    if (parameters.size() > options.max_params) {
        return std::unexpected(MediaError{MediaErrorCode::too_many_params, options.max_params});
    }
    for (const auto& p : parameters) {
        if (!is_valid_ascii_field_value(p.value, options.allow_htab)) {
            const auto ctl = find_disallowed_control(p.value, options.allow_htab);
            return std::unexpected(MediaError{
                ctl ? MediaErrorCode::control_char : MediaErrorCode::invalid_parameter,
                ctl.value_or(0),
            });
        }
        auto added = out.add_parameter(p.name, p.value, options.duplicate_policy, options.max_params);
        if (!added) {
            return std::unexpected(added.error());
        }
    }
    return out;
}

std::string MediaType::essence() const {
    if (empty()) {
        return {};
    }
    std::string out;
    out.reserve(type_.size() + 1 + subtype_.size());
    out.append(type_);
    out.push_back('/');
    out.append(subtype_);
    return out;
}

std::optional<std::string_view> MediaType::structured_syntax_suffix() const& noexcept {
    const std::size_t plus = subtype_.rfind('+');
    if (plus == std::string::npos || plus == 0 || plus + 1 >= subtype_.size()) {
        return std::nullopt;
    }
    return std::string_view(subtype_).substr(plus + 1);
}

std::optional<std::string_view> MediaType::parameter(std::string_view name) const& noexcept {
    return find_first_param<MediaParameter>(parameters_, name);
}

std::vector<std::string_view> MediaType::parameters(std::string_view name) const& {
    return find_all_params<MediaParameter>(parameters_, name);
}

bool MediaType::is(std::string_view type, std::string_view subtype) const noexcept {
    return ascii_iequals(type_, type) && ascii_iequals(subtype_, subtype);
}

Result<void, MediaError> MediaType::set_type(std::string_view type) {
    if (!is_valid_token(type)) {
        return std::unexpected(MediaError{MediaErrorCode::invalid_media_type, 0});
    }
    type_ = ascii_lower_copy(type);
    return {};
}

Result<void, MediaError> MediaType::set_subtype(std::string_view subtype) {
    if (!is_valid_token(subtype)) {
        return std::unexpected(MediaError{MediaErrorCode::invalid_media_type, 0});
    }
    subtype_ = ascii_lower_copy(subtype);
    return {};
}

Result<void, MediaError> MediaType::add_parameter(
    std::string_view name,
    std::string_view value,
    DuplicateParameterPolicy policy,
    std::size_t max_params) {
    if (!is_valid_token(name)) {
        return std::unexpected(MediaError{MediaErrorCode::invalid_parameter, 0});
    }
    if (const auto ctl = find_disallowed_control(value, true)) {
        return std::unexpected(MediaError{MediaErrorCode::control_char, *ctl});
    }
    if (!is_valid_ascii_field_value(value, true)) {
        return std::unexpected(MediaError{MediaErrorCode::invalid_parameter, 0});
    }
    std::string lower_name = ascii_lower_copy(name);
    const bool exists = std::any_of(parameters_.begin(), parameters_.end(), [&](const MediaParameter& p) {
        return p.name == lower_name;
    });
    if ((policy == DuplicateParameterPolicy::preserve_all || !exists) && parameters_.size() >= max_params) {
        return std::unexpected(MediaError{MediaErrorCode::too_many_params, max_params});
    }
    return apply_duplicate_policy(parameters_, MediaParameter{std::move(lower_name), std::string(value)}, policy, 0);
}

Result<void, MediaError> MediaType::set_parameter(
    std::string_view name, std::string_view value, std::size_t max_params) {
    if (!is_valid_token(name)) {
        return std::unexpected(MediaError{MediaErrorCode::invalid_parameter, 0});
    }
    if (const auto ctl = find_disallowed_control(value, true)) {
        return std::unexpected(MediaError{MediaErrorCode::control_char, *ctl});
    }
    if (!is_valid_ascii_field_value(value, true)) {
        return std::unexpected(MediaError{MediaErrorCode::invalid_parameter, 0});
    }
    std::string lower_name = ascii_lower_copy(name);
    const bool exists = std::any_of(parameters_.begin(), parameters_.end(), [&](const MediaParameter& p) {
        return p.name == lower_name;
    });
    if (!exists && parameters_.size() >= max_params) {
        return std::unexpected(MediaError{MediaErrorCode::too_many_params, max_params});
    }
    erase_parameter(lower_name);
    parameters_.push_back(MediaParameter{std::move(lower_name), std::string(value)});
    return {};
}

std::size_t MediaType::erase_parameter(std::string_view name) {
    return erase_params_by_name(parameters_, name);
}

Result<std::string, MediaError> MediaType::serialize(MediaFormatOptions options) const {
    if (!is_valid_token(type_) || !is_valid_token(subtype_)) {
        return std::unexpected(MediaError{MediaErrorCode::invalid_media_type, 0});
    }
    std::string out;
    if (auto ok = append_bounded(out, ascii_lower_copy(type_), options.max_bytes); !ok) {
        return std::unexpected(ok.error());
    }
    if (auto ok = append_bounded(out, "/", options.max_bytes); !ok) {
        return std::unexpected(ok.error());
    }
    if (auto ok = append_bounded(out, ascii_lower_copy(subtype_), options.max_bytes); !ok) {
        return std::unexpected(ok.error());
    }
    for (const auto& param : parameters_) {
        if (!is_valid_token(param.name)) {
            return std::unexpected(MediaError{MediaErrorCode::unserializable_value, 0});
        }
        if (auto ok = append_bounded(out, "; ", options.max_bytes); !ok) {
            return std::unexpected(ok.error());
        }
        if (auto ok = append_bounded(out, ascii_lower_copy(param.name), options.max_bytes); !ok) {
            return std::unexpected(ok.error());
        }
        if (auto ok = append_bounded(out, "=", options.max_bytes); !ok) {
            return std::unexpected(ok.error());
        }
        if (auto ok = append_formatted_regular_value(
                out, param.value, options.always_quote_values, options);
            !ok) {
            return std::unexpected(ok.error());
        }
    }
    return out;
}

Result<ContentDisposition, MediaError> ContentDisposition::parse(
    std::string_view input, ContentDispositionOptions options) {
    auto bounds = prepare_field_bounds(input, options.max_bytes, options.allow_htab);
    if (!bounds) {
        return std::unexpected(bounds.error());
    }
    std::size_t pos = bounds->first;
    const std::size_t end = bounds->second;

    const std::string_view raw_type = scan_token(input, pos, end);
    if (raw_type.empty()) {
        return std::unexpected(MediaError{MediaErrorCode::invalid_disposition_type, pos});
    }

    CommonParseConfig config{
        .max_bytes = options.max_bytes,
        .max_params = options.max_params,
        .duplicate_policy = options.duplicate_policy,
        .allow_empty_parameters = options.allow_empty_parameters,
        .allow_whitespace_around_equals = options.allow_whitespace_around_equals,
        .allow_htab = options.allow_htab,
        .filename_star_mode = options.decode_filename_star
            ? ExtParamMode::decode_utf8
            : ExtParamMode::reject_unsupported,
        .other_ext_mode = options.decode_ext_params
            ? ExtParamMode::decode_utf8
            : ExtParamMode::reject_unsupported,
    };

    auto parsed_params = parse_parameter_list(input, pos, end, config);
    if (!parsed_params) {
        return std::unexpected(parsed_params.error());
    }

    ContentDisposition out;
    out.disposition_type_ = ascii_lower_copy(raw_type);
    out.parameters_ = std::move(*parsed_params);
    return out;
}

Result<ContentDisposition, MediaError> ContentDisposition::make(
    std::string_view disposition_type,
    std::span<const DispositionParameter> parameters,
    ContentDispositionOptions options) {
    ContentDisposition out;
    if (auto ok = out.set_disposition_type(disposition_type); !ok) {
        return std::unexpected(ok.error());
    }
    if (parameters.size() > options.max_params) {
        return std::unexpected(MediaError{MediaErrorCode::too_many_params, options.max_params});
    }
    for (const auto& p : parameters) {
        const bool ends_with_star = p.name.ends_with('*');
        if (p.is_ext != ends_with_star) {
            return std::unexpected(MediaError{MediaErrorCode::invalid_parameter, 0});
        }
        if (p.is_ext) {
            const bool allowed = ascii_iequals(p.name, "filename*")
                ? options.decode_filename_star
                : options.decode_ext_params;
            if (!allowed) {
                return std::unexpected(MediaError{MediaErrorCode::unsupported_ext_param, 0});
            }
            auto added = out.add_ext_parameter(
                p.name,
                p.value,
                p.language.value_or(std::string{}),
                options.duplicate_policy,
                options.max_params);
            if (!added) {
                return std::unexpected(added.error());
            }
        } else {
            if (p.language.has_value()) {
                return std::unexpected(MediaError{MediaErrorCode::invalid_parameter, 0});
            }
            if (!is_valid_ascii_field_value(p.value, options.allow_htab)) {
                const auto ctl = find_disallowed_control(p.value, options.allow_htab);
                return std::unexpected(MediaError{
                    ctl ? MediaErrorCode::control_char : MediaErrorCode::invalid_parameter,
                    ctl.value_or(0),
                });
            }
            auto added = out.add_parameter(
                p.name, p.value, options.duplicate_policy, options.max_params);
            if (!added) {
                return std::unexpected(added.error());
            }
        }
    }
    return out;
}

bool ContentDisposition::is_inline() const noexcept {
    return disposition_type_ == "inline";
}

bool ContentDisposition::is_attachment() const noexcept {
    return disposition_type_ == "attachment";
}

bool ContentDisposition::is_form_data() const noexcept {
    return disposition_type_ == "form-data";
}

bool ContentDisposition::is(std::string_view disposition_type) const noexcept {
    return ascii_iequals(disposition_type_, disposition_type);
}

std::optional<std::string_view> ContentDisposition::parameter(std::string_view name) const& noexcept {
    return find_first_param<DispositionParameter>(parameters_, name);
}

std::vector<std::string_view> ContentDisposition::parameters(std::string_view name) const& {
    return find_all_params<DispositionParameter>(parameters_, name);
}

std::optional<std::string_view> ContentDisposition::filename() const& noexcept {
    if (const auto ext = ext_filename()) {
        return ext;
    }
    return ascii_filename();
}

std::optional<std::string_view> ContentDisposition::ascii_filename() const& noexcept {
    return parameter("filename");
}

std::optional<std::string_view> ContentDisposition::ext_filename() const& noexcept {
    return parameter("filename*");
}

std::optional<std::string_view> ContentDisposition::ext_filename_language() const& noexcept {
    for (const auto& p : parameters_) {
        if (ascii_iequals(p.name, "filename*") && p.language.has_value() && !p.language->empty()) {
            return std::string_view(*p.language);
        }
    }
    return std::nullopt;
}

Result<void, MediaError> ContentDisposition::set_disposition_type(std::string_view disposition_type) {
    if (!is_valid_token(disposition_type)) {
        return std::unexpected(MediaError{MediaErrorCode::invalid_disposition_type, 0});
    }
    disposition_type_ = ascii_lower_copy(disposition_type);
    return {};
}

Result<void, MediaError> ContentDisposition::add_parameter(
    std::string_view name,
    std::string_view value,
    DuplicateParameterPolicy policy,
    std::size_t max_params) {
    if (!is_valid_token(name) || name.ends_with('*')) {
        return std::unexpected(MediaError{MediaErrorCode::invalid_parameter, 0});
    }
    if (const auto ctl = find_disallowed_control(value, true)) {
        return std::unexpected(MediaError{MediaErrorCode::control_char, *ctl});
    }
    if (!is_valid_ascii_field_value(value, true)) {
        return std::unexpected(MediaError{MediaErrorCode::invalid_parameter, 0});
    }
    std::string lower_name = ascii_lower_copy(name);
    const bool exists = std::any_of(parameters_.begin(), parameters_.end(), [&](const DispositionParameter& p) {
        return p.name == lower_name;
    });
    if ((policy == DuplicateParameterPolicy::preserve_all || !exists) && parameters_.size() >= max_params) {
        return std::unexpected(MediaError{MediaErrorCode::too_many_params, max_params});
    }
    DispositionParameter item{
        .name = std::move(lower_name),
        .value = std::string(value),
        .language = std::nullopt,
        .is_ext = false,
    };
    return apply_duplicate_policy(parameters_, std::move(item), policy, 0);
}

Result<void, MediaError> ContentDisposition::add_ext_parameter(
    std::string_view name,
    std::string_view utf8_value,
    std::string_view language,
    DuplicateParameterPolicy policy,
    std::size_t max_params) {
    if (!is_valid_token(name) || !name.ends_with('*')) {
        return std::unexpected(MediaError{MediaErrorCode::invalid_parameter, 0});
    }
    if (!language.empty() && !is_valid_language_tag(language)) {
        return std::unexpected(MediaError{MediaErrorCode::invalid_ext_value, 0});
    }
    if (const auto ctl = find_disallowed_control(utf8_value, false)) {
        return std::unexpected(MediaError{MediaErrorCode::control_char, *ctl});
    }
    if (const auto err = find_invalid_utf8(utf8_value)) {
        return std::unexpected(MediaError{MediaErrorCode::invalid_utf8, *err});
    }
    std::string lower_name = ascii_lower_copy(name);
    const bool exists = std::any_of(parameters_.begin(), parameters_.end(), [&](const DispositionParameter& p) {
        return p.name == lower_name;
    });
    if ((policy == DuplicateParameterPolicy::preserve_all || !exists) && parameters_.size() >= max_params) {
        return std::unexpected(MediaError{MediaErrorCode::too_many_params, max_params});
    }
    DispositionParameter item{
        .name = std::move(lower_name),
        .value = std::string(utf8_value),
        .language = language.empty() ? std::nullopt : std::optional<std::string>(language),
        .is_ext = true,
    };
    return apply_duplicate_policy(parameters_, std::move(item), policy, 0);
}

Result<void, MediaError> ContentDisposition::set_parameter(
    std::string_view name, std::string_view value, std::size_t max_params) {
    if (!is_valid_token(name) || name.ends_with('*')) {
        return std::unexpected(MediaError{MediaErrorCode::invalid_parameter, 0});
    }
    if (const auto ctl = find_disallowed_control(value, true)) {
        return std::unexpected(MediaError{MediaErrorCode::control_char, *ctl});
    }
    if (!is_valid_ascii_field_value(value, true)) {
        return std::unexpected(MediaError{MediaErrorCode::invalid_parameter, 0});
    }
    std::string lower_name = ascii_lower_copy(name);
    const bool exists = std::any_of(parameters_.begin(), parameters_.end(), [&](const DispositionParameter& p) {
        return p.name == lower_name;
    });
    if (!exists && parameters_.size() >= max_params) {
        return std::unexpected(MediaError{MediaErrorCode::too_many_params, max_params});
    }
    erase_parameter(lower_name);
    parameters_.push_back(DispositionParameter{
        .name = std::move(lower_name),
        .value = std::string(value),
        .language = std::nullopt,
        .is_ext = false,
    });
    return {};
}

Result<void, MediaError> ContentDisposition::set_ext_parameter(
    std::string_view name,
    std::string_view utf8_value,
    std::string_view language,
    std::size_t max_params) {
    if (!is_valid_token(name) || !name.ends_with('*')) {
        return std::unexpected(MediaError{MediaErrorCode::invalid_parameter, 0});
    }
    if (!language.empty() && !is_valid_language_tag(language)) {
        return std::unexpected(MediaError{MediaErrorCode::invalid_ext_value, 0});
    }
    if (const auto ctl = find_disallowed_control(utf8_value, false)) {
        return std::unexpected(MediaError{MediaErrorCode::control_char, *ctl});
    }
    if (const auto err = find_invalid_utf8(utf8_value)) {
        return std::unexpected(MediaError{MediaErrorCode::invalid_utf8, *err});
    }
    std::string lower_name = ascii_lower_copy(name);
    const bool exists = std::any_of(parameters_.begin(), parameters_.end(), [&](const DispositionParameter& p) {
        return p.name == lower_name;
    });
    if (!exists && parameters_.size() >= max_params) {
        return std::unexpected(MediaError{MediaErrorCode::too_many_params, max_params});
    }
    erase_parameter(lower_name);
    parameters_.push_back(DispositionParameter{
        .name = std::move(lower_name),
        .value = std::string(utf8_value),
        .language = language.empty() ? std::nullopt : std::optional<std::string>(language),
        .is_ext = true,
    });
    return {};
}

Result<void, MediaError> ContentDisposition::set_filename(
    std::string_view filename, std::size_t max_params) {
    return set_parameter("filename", filename, max_params);
}

Result<void, MediaError> ContentDisposition::set_ext_filename(
    std::string_view utf8_filename, std::string_view language, std::size_t max_params) {
    return set_ext_parameter("filename*", utf8_filename, language, max_params);
}

std::size_t ContentDisposition::erase_parameter(std::string_view name) {
    return erase_params_by_name(parameters_, name);
}

Result<std::string, MediaError> ContentDisposition::serialize(MediaFormatOptions options) const {
    if (!is_valid_token(disposition_type_)) {
        return std::unexpected(MediaError{MediaErrorCode::invalid_disposition_type, 0});
    }
    std::string out;
    if (auto ok = append_bounded(out, ascii_lower_copy(disposition_type_), options.max_bytes); !ok) {
        return std::unexpected(ok.error());
    }
    for (const auto& param : parameters_) {
        if (!is_valid_token(param.name)) {
            return std::unexpected(MediaError{MediaErrorCode::unserializable_value, 0});
        }
        const std::string lower_name = ascii_lower_copy(param.name);
        if (auto ok = append_bounded(out, "; ", options.max_bytes); !ok) {
            return std::unexpected(ok.error());
        }
        if (auto ok = append_bounded(out, lower_name, options.max_bytes); !ok) {
            return std::unexpected(ok.error());
        }
        if (auto ok = append_bounded(out, "=", options.max_bytes); !ok) {
            return std::unexpected(ok.error());
        }
        if (param.is_ext || lower_name.ends_with('*')) {
            if (auto ok = append_formatted_ext_value(out, param.value, param.language, options); !ok) {
                return std::unexpected(ok.error());
            }
        } else {
            const bool force_quote =
                options.always_quote_values || (options.quote_filename && lower_name == "filename");
            if (auto ok = append_formatted_regular_value(out, param.value, force_quote, options); !ok) {
                return std::unexpected(ok.error());
            }
        }
    }
    return out;
}

Result<MediaType, MediaError> parse_media_type(
    std::string_view input, MediaParseOptions options) {
    return MediaType::parse(input, options);
}

Result<std::string, MediaError> serialize_media_type(
    const MediaType& media_type, MediaFormatOptions options) {
    return media_type.serialize(options);
}

Result<ContentDisposition, MediaError> parse_content_disposition(
    std::string_view input, ContentDispositionOptions options) {
    return ContentDisposition::parse(input, options);
}

Result<std::string, MediaError> serialize_content_disposition(
    const ContentDisposition& disposition, MediaFormatOptions options) {
    return disposition.serialize(options);
}

} // namespace cx::http
