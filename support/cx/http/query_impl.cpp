// SPDX-License-Identifier: Apache-2.0

#include "cx/http/query.hpp"

#include <algorithm>
#include <utility>

namespace cx::http {
namespace {

constexpr char kUpperHex[] = "0123456789ABCDEF";

bool has_nul(std::string_view sv) noexcept {
    return sv.find('\0') != std::string_view::npos;
}

constexpr bool is_unreserved(unsigned char ch) noexcept {
    return (ch >= 'A' && ch <= 'Z') ||
           (ch >= 'a' && ch <= 'z') ||
           (ch >= '0' && ch <= '9') ||
           ch == '-' || ch == '.' || ch == '_' || ch == '~';
}

constexpr int hex_digit_value(char ch) noexcept {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'A' && ch <= 'F') {
        return 10 + (ch - 'A');
    }
    if (ch >= 'a' && ch <= 'f') {
        return 10 + (ch - 'a');
    }
    return -1;
}

Result<TextView, QueryError> validate_text_slice(std::string_view sv) {
    if (has_nul(sv)) {
        return std::unexpected(QueryError::nul_byte);
    }
    auto checked = TextView::check(sv);
    if (!checked) {
        return std::unexpected(QueryError::invalid_utf8);
    }
    return *checked;
}

Result<Text, QueryError> make_text(std::string_view sv) {
    if (has_nul(sv)) {
        return std::unexpected(QueryError::nul_byte);
    }
    auto text = Text::from_utf8(sv);
    if (!text) {
        return std::unexpected(QueryError::invalid_utf8);
    }
    return std::move(*text);
}

Result<void, QueryError> append_decoded_component(
    std::string_view encoded,
    bool plus_as_space,
    std::size_t& remaining_decoded_bytes,
    std::string& out) {
    for (std::size_t i = 0; i < encoded.size();) {
        char decoded_ch = encoded[i];
        if (decoded_ch == '%') {
            if (encoded.size() - i < 3) {
                return std::unexpected(QueryError::invalid_percent_encoding);
            }
            const int hi = hex_digit_value(encoded[i + 1]);
            const int lo = hex_digit_value(encoded[i + 2]);
            if (hi < 0 || lo < 0) {
                return std::unexpected(QueryError::invalid_percent_encoding);
            }
            decoded_ch = static_cast<char>((hi << 4) | lo);
            i += 3;
        } else if (plus_as_space && decoded_ch == '+') {
            decoded_ch = ' ';
            ++i;
        } else {
            ++i;
        }

        if (remaining_decoded_bytes == 0) {
            return std::unexpected(QueryError::decoded_budget_exceeded);
        }
        --remaining_decoded_bytes;
        out.push_back(decoded_ch);
    }
    return {};
}

Result<void, QueryError> append_encoded_component(
    std::string_view raw,
    bool plus_as_space,
    std::size_t& remaining_output_bytes,
    std::string& out) {
    for (const char raw_ch : raw) {
        const auto byte = static_cast<unsigned char>(raw_ch);
        if (plus_as_space && byte == ' ') {
            if (remaining_output_bytes < 1) {
                return std::unexpected(QueryError::output_budget_exceeded);
            }
            --remaining_output_bytes;
            out.push_back('+');
        } else if (is_unreserved(byte)) {
            if (remaining_output_bytes < 1) {
                return std::unexpected(QueryError::output_budget_exceeded);
            }
            --remaining_output_bytes;
            out.push_back(raw_ch);
        } else {
            if (remaining_output_bytes < 3) {
                return std::unexpected(QueryError::output_budget_exceeded);
            }
            remaining_output_bytes -= 3;
            out.push_back('%');
            out.push_back(kUpperHex[(byte >> 4) & 0x0F]);
            out.push_back(kUpperHex[byte & 0x0F]);
        }
    }
    return {};
}

Result<Query, QueryError> parse_impl(
    std::string_view raw,
    const QueryOptions& options,
    bool validate_text) {
    if (raw.size() > options.max_input_bytes) {
        return std::unexpected(QueryError::input_too_large);
    }
    if (validate_text && has_nul(raw)) {
        return std::unexpected(QueryError::nul_byte);
    }

    if (options.strip_leading_question_mark && !raw.empty() && raw.front() == '?') {
        raw.remove_prefix(1);
    }

    std::vector<QueryEntry> entries;
    if (raw.empty()) {
        return Query(std::move(entries));
    }

    std::size_t remaining_decoded_bytes = options.max_decoded_bytes;
    std::size_t pos = 0;
    while (pos <= raw.size()) {
        const std::size_t amp = raw.find('&', pos);
        const std::string_view segment = (amp == std::string_view::npos)
            ? raw.substr(pos)
            : raw.substr(pos, amp - pos);

        if (!(segment.empty() && options.skip_empty_segments)) {
            if (entries.size() >= options.max_fields) {
                return std::unexpected(QueryError::too_many_fields);
            }

            const std::size_t eq = segment.find('=');
            const std::string_view raw_key = (eq == std::string_view::npos)
                ? segment
                : segment.substr(0, eq);
            const bool has_value = (eq != std::string_view::npos);

            QueryEntry entry;
            if (auto r = append_decoded_component(
                    raw_key,
                    options.plus_as_space,
                    remaining_decoded_bytes,
                    entry.key);
                !r) {
                return std::unexpected(r.error());
            }
            if (validate_text) {
                if (auto tv = validate_text_slice(entry.key); !tv) {
                    return std::unexpected(tv.error());
                }
            }

            if (has_value) {
                std::string decoded_val;
                const std::string_view raw_val = segment.substr(eq + 1);
                if (auto r = append_decoded_component(
                        raw_val,
                        options.plus_as_space,
                        remaining_decoded_bytes,
                        decoded_val);
                    !r) {
                    return std::unexpected(r.error());
                }
                if (validate_text) {
                    if (auto tv = validate_text_slice(decoded_val); !tv) {
                        return std::unexpected(tv.error());
                    }
                }
                entry.value = std::move(decoded_val);
            }

            entries.push_back(std::move(entry));
        }

        if (amp == std::string_view::npos) {
            break;
        }
        pos = amp + 1;
    }

    return Query(std::move(entries));
}

} // namespace

Query::Query(std::vector<QueryEntry> entries) noexcept
    : entries_(std::move(entries)) {}

Result<Query, QueryError> Query::parse(TextView input, const QueryOptions& options) {
    return parse_impl(input.utf8(), options, true);
}

Result<Query, QueryError> Query::parse_utf8(std::string_view input, const QueryOptions& options) {
    if (input.size() > options.max_input_bytes) {
        return std::unexpected(QueryError::input_too_large);
    }
    auto tv = validate_text_slice(input);
    if (!tv) {
        return std::unexpected(tv.error());
    }
    return parse(*tv, options);
}

Result<Query, QueryError> Query::parse_bytes(std::string_view input, const QueryOptions& options) {
    return parse_impl(input, options, false);
}

Result<std::string, QueryError> Query::encode(const QueryOptions& options) const {
    if (entries_.size() > options.max_fields) {
        return std::unexpected(QueryError::too_many_fields);
    }

    std::string out;
    std::size_t remaining_output_bytes = options.max_output_bytes;
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        if (i > 0) {
            if (remaining_output_bytes < 1) {
                return std::unexpected(QueryError::output_budget_exceeded);
            }
            --remaining_output_bytes;
            out.push_back('&');
        }

        if (auto r = append_encoded_component(
                entries_[i].key,
                options.plus_as_space,
                remaining_output_bytes,
                out);
            !r) {
            return std::unexpected(r.error());
        }

        if (entries_[i].value.has_value()) {
            if (remaining_output_bytes < 1) {
                return std::unexpected(QueryError::output_budget_exceeded);
            }
            --remaining_output_bytes;
            out.push_back('=');

            if (auto r = append_encoded_component(
                    *entries_[i].value,
                    options.plus_as_space,
                    remaining_output_bytes,
                    out);
                !r) {
                return std::unexpected(r.error());
            }
        }
    }
    return out;
}

Result<Text, QueryError> Query::encode_text(const QueryOptions& options) const {
    if (entries_.size() > options.max_fields) {
        return std::unexpected(QueryError::too_many_fields);
    }
    for (const auto& entry : entries_) {
        if (auto tv = validate_text_slice(entry.key); !tv) {
            return std::unexpected(tv.error());
        }
        if (entry.value.has_value()) {
            if (auto tv = validate_text_slice(*entry.value); !tv) {
                return std::unexpected(tv.error());
            }
        }
    }
    auto encoded = encode(options);
    if (!encoded) {
        return std::unexpected(encoded.error());
    }
    return make_text(*encoded);
}

const QueryEntry* Query::entry(std::size_t index) const& noexcept {
    if (index >= entries_.size()) {
        return nullptr;
    }
    return &entries_[index];
}

bool Query::contains(std::string_view key) const noexcept {
    return find_first(key) != nullptr;
}

std::size_t Query::count(std::string_view key) const noexcept {
    std::size_t matches = 0;
    for (const auto& entry : entries_) {
        if (entry.key == key) {
            ++matches;
        }
    }
    return matches;
}

const QueryEntry* Query::find_first(std::string_view key) const& noexcept {
    for (const auto& entry : entries_) {
        if (entry.key == key) {
            return &entry;
        }
    }
    return nullptr;
}

std::optional<std::string_view> Query::first_value(std::string_view key) const& noexcept {
    const QueryEntry* found = find_first(key);
    if (found == nullptr || !found->value.has_value()) {
        return std::nullopt;
    }
    return std::string_view(*found->value);
}

std::vector<std::optional<std::string_view>> Query::all_values(std::string_view key) const& {
    std::vector<std::optional<std::string_view>> result;
    for (const auto& entry : entries_) {
        if (entry.key == key) {
            if (entry.value.has_value()) {
                result.emplace_back(std::string_view(*entry.value));
            } else {
                result.emplace_back(std::nullopt);
            }
        }
    }
    return result;
}

Result<std::optional<Text>, QueryError> Query::first_text(std::string_view key) const {
    const QueryEntry* found = find_first(key);
    if (found == nullptr || !found->value.has_value()) {
        return std::optional<Text>{std::nullopt};
    }
    auto text = make_text(*found->value);
    if (!text) {
        return std::unexpected(text.error());
    }
    return std::optional<Text>{std::move(*text)};
}

Result<std::vector<std::optional<Text>>, QueryError> Query::all_texts(std::string_view key) const {
    std::vector<std::optional<Text>> result;
    for (const auto& entry : entries_) {
        if (entry.key == key) {
            if (entry.value.has_value()) {
                auto text = make_text(*entry.value);
                if (!text) {
                    return std::unexpected(text.error());
                }
                result.emplace_back(std::move(*text));
            } else {
                result.emplace_back(std::nullopt);
            }
        }
    }
    return result;
}

Result<void, QueryError> Query::append(TextView key, std::optional<TextView> value) {
    if (has_nul(key.utf8())) {
        return std::unexpected(QueryError::nul_byte);
    }
    if (value.has_value() && has_nul(value->utf8())) {
        return std::unexpected(QueryError::nul_byte);
    }
    append_bytes(
        key.utf8(),
        value.has_value() ? std::optional<std::string_view>(value->utf8()) : std::nullopt);
    return {};
}

Result<void, QueryError> Query::append_utf8(
    std::string_view key,
    std::optional<std::string_view> value) {
    auto checked_key = validate_text_slice(key);
    if (!checked_key) {
        return std::unexpected(checked_key.error());
    }
    if (value.has_value()) {
        auto checked_val = validate_text_slice(*value);
        if (!checked_val) {
            return std::unexpected(checked_val.error());
        }
        return append(*checked_key, *checked_val);
    }
    return append(*checked_key, std::nullopt);
}

void Query::append_bytes(std::string_view key, std::optional<std::string_view> value) {
    std::string owned_key(key);
    std::optional<std::string> owned_value;
    if (value.has_value()) {
        owned_value.emplace(*value);
    }
    entries_.push_back(QueryEntry{std::move(owned_key), std::move(owned_value)});
}

Result<void, QueryError> Query::set(TextView key, std::optional<TextView> value) {
    if (has_nul(key.utf8())) {
        return std::unexpected(QueryError::nul_byte);
    }
    if (value.has_value() && has_nul(value->utf8())) {
        return std::unexpected(QueryError::nul_byte);
    }
    set_bytes(
        key.utf8(),
        value.has_value() ? std::optional<std::string_view>(value->utf8()) : std::nullopt);
    return {};
}

Result<void, QueryError> Query::set_utf8(
    std::string_view key,
    std::optional<std::string_view> value) {
    auto checked_key = validate_text_slice(key);
    if (!checked_key) {
        return std::unexpected(checked_key.error());
    }
    if (value.has_value()) {
        auto checked_val = validate_text_slice(*value);
        if (!checked_val) {
            return std::unexpected(checked_val.error());
        }
        return set(*checked_key, *checked_val);
    }
    return set(*checked_key, std::nullopt);
}

void Query::set_bytes(std::string_view key, std::optional<std::string_view> value) {
    std::string owned_key(key);
    std::optional<std::string> owned_value;
    if (value.has_value()) {
        owned_value.emplace(*value);
    }

    bool replaced = false;
    std::vector<QueryEntry> updated;
    updated.reserve(entries_.size() + 1);
    for (auto& existing : entries_) {
        if (existing.key == owned_key) {
            if (!replaced) {
                updated.push_back(QueryEntry{owned_key, std::move(owned_value)});
                replaced = true;
            }
        } else {
            updated.push_back(std::move(existing));
        }
    }
    if (!replaced) {
        updated.push_back(QueryEntry{std::move(owned_key), std::move(owned_value)});
    }
    entries_ = std::move(updated);
}

std::size_t Query::remove(std::string_view key) noexcept {
    std::string target(key);
    return std::erase_if(entries_, [&target](const QueryEntry& entry) {
        return entry.key == target;
    });
}

Result<std::string, QueryError> encode_component_bytes(
    std::string_view raw,
    const QueryOptions& options) {
    if (raw.size() > options.max_input_bytes) {
        return std::unexpected(QueryError::input_too_large);
    }
    std::string out;
    std::size_t remaining = options.max_output_bytes;
    if (auto r = append_encoded_component(raw, options.plus_as_space, remaining, out); !r) {
        return std::unexpected(r.error());
    }
    return out;
}

Result<Text, QueryError> encode_component_text(
    TextView input,
    const QueryOptions& options) {
    const std::string_view sv = input.utf8();
    if (sv.size() > options.max_input_bytes) {
        return std::unexpected(QueryError::input_too_large);
    }
    if (has_nul(sv)) {
        return std::unexpected(QueryError::nul_byte);
    }
    auto encoded = encode_component_bytes(sv, options);
    if (!encoded) {
        return std::unexpected(encoded.error());
    }
    return make_text(*encoded);
}

Result<Text, QueryError> encode_component_utf8(
    std::string_view input,
    const QueryOptions& options) {
    if (input.size() > options.max_input_bytes) {
        return std::unexpected(QueryError::input_too_large);
    }
    auto tv = validate_text_slice(input);
    if (!tv) {
        return std::unexpected(tv.error());
    }
    return encode_component_text(*tv, options);
}

Result<std::string, QueryError> decode_component_bytes(
    std::string_view encoded,
    const QueryOptions& options) {
    if (encoded.size() > options.max_input_bytes) {
        return std::unexpected(QueryError::input_too_large);
    }
    std::string out;
    std::size_t remaining = options.max_decoded_bytes;
    if (auto r = append_decoded_component(encoded, options.plus_as_space, remaining, out); !r) {
        return std::unexpected(r.error());
    }
    return out;
}

Result<Text, QueryError> decode_component_text(
    TextView encoded,
    const QueryOptions& options) {
    const std::string_view sv = encoded.utf8();
    if (sv.size() > options.max_input_bytes) {
        return std::unexpected(QueryError::input_too_large);
    }
    if (has_nul(sv)) {
        return std::unexpected(QueryError::nul_byte);
    }
    auto decoded = decode_component_bytes(sv, options);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    return make_text(*decoded);
}

Result<Text, QueryError> decode_component_utf8(
    std::string_view encoded,
    const QueryOptions& options) {
    if (encoded.size() > options.max_input_bytes) {
        return std::unexpected(QueryError::input_too_large);
    }
    auto tv = validate_text_slice(encoded);
    if (!tv) {
        return std::unexpected(tv.error());
    }
    return decode_component_text(*tv, options);
}

} // namespace cx::http
