// SPDX-License-Identifier: Apache-2.0

#ifndef CX_HTTP_BUILDING_MODULE
#include <expected>
#include <utility>
#endif

namespace cx::http {
namespace {

constexpr char to_ascii_lower(char ch) noexcept {
    if (ch >= 'A' && ch <= 'Z') {
        return static_cast<char>(ch + ('a' - 'A'));
    }
    return ch;
}

constexpr bool is_tchar(char ch) noexcept {
    if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')) {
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

bool is_valid_header_name(std::string_view name) noexcept {
    if (name.empty()) {
        return false;
    }
    for (char ch : name) {
        if (!is_tchar(ch)) {
            return false;
        }
    }
    return true;
}

bool is_valid_header_value(std::string_view value) noexcept {
    for (char ch : value) {
        const auto uc = static_cast<unsigned char>(ch);
        if (uc < 0x20u && ch != '\t') {
            return false;
        }
        if (uc == 0x7Fu) {
            return false;
        }
    }
    return true;
}

bool ascii_iequals(std::string_view lhs, std::string_view rhs) noexcept {
    if (lhs.size() != rhs.size()) {
        return false;
    }
    for (std::size_t i = 0; i < lhs.size(); ++i) {
        if (to_ascii_lower(lhs[i]) != to_ascii_lower(rhs[i])) {
            return false;
        }
    }
    return true;
}

} // namespace

Result<void, HeaderError> Headers::append(std::string_view name, std::string_view value) {
    if (!is_valid_header_name(name)) {
        return std::unexpected(HeaderError::invalid_name);
    }
    if (!is_valid_header_value(value)) {
        return std::unexpected(HeaderError::invalid_value);
    }
    if (fields_.size() >= options_.max_fields) {
        return std::unexpected(HeaderError::too_many_fields);
    }
    if (name.size() > options_.max_bytes || value.size() > options_.max_bytes - name.size()) {
        return std::unexpected(HeaderError::too_many_bytes);
    }
    const std::size_t entry_bytes = name.size() + value.size();
    if (entry_bytes > options_.max_bytes - bytes_) {
        return std::unexpected(HeaderError::too_many_bytes);
    }

    fields_.push_back(Header{std::string(name), std::string(value)});
    bytes_ += entry_bytes;
    return {};
}

Result<void, HeaderError> Headers::set(std::string_view name, std::string_view value) {
    if (!is_valid_header_name(name)) {
        return std::unexpected(HeaderError::invalid_name);
    }
    if (!is_valid_header_value(value)) {
        return std::unexpected(HeaderError::invalid_value);
    }

    std::size_t match_count = 0;
    std::size_t removed_bytes = 0;
    std::size_t first_match = fields_.size();
    for (std::size_t i = 0; i < fields_.size(); ++i) {
        if (ascii_iequals(fields_[i].name, name)) {
            if (match_count == 0) {
                first_match = i;
            }
            ++match_count;
            removed_bytes += fields_[i].name.size() + fields_[i].value.size();
        }
    }

    const std::size_t new_count = fields_.size() - match_count + 1;
    if (new_count > options_.max_fields) {
        return std::unexpected(HeaderError::too_many_fields);
    }
    if (name.size() > options_.max_bytes || value.size() > options_.max_bytes - name.size()) {
        return std::unexpected(HeaderError::too_many_bytes);
    }
    const std::size_t entry_bytes = name.size() + value.size();
    const std::size_t remaining_bytes = bytes_ - removed_bytes;
    if (entry_bytes > options_.max_bytes - remaining_bytes) {
        return std::unexpected(HeaderError::too_many_bytes);
    }

    Header replacement{std::string(name), std::string(value)};
    if (match_count == 0) {
        fields_.push_back(std::move(replacement));
    } else {
        fields_[first_match] = std::move(replacement);
        if (match_count > 1) {
            std::size_t write_idx = first_match + 1;
            for (std::size_t read_idx = first_match + 1; read_idx < fields_.size(); ++read_idx) {
                if (!ascii_iequals(fields_[read_idx].name, name)) {
                    if (write_idx != read_idx) {
                        fields_[write_idx] = std::move(fields_[read_idx]);
                    }
                    ++write_idx;
                }
            }
            fields_.erase(fields_.begin() + static_cast<std::ptrdiff_t>(write_idx), fields_.end());
        }
    }
    bytes_ = remaining_bytes + entry_bytes;
    return {};
}

void Headers::erase(std::string_view name) {
    std::size_t write_idx = 0;
    std::size_t removed_bytes = 0;
    for (std::size_t read_idx = 0; read_idx < fields_.size(); ++read_idx) {
        if (ascii_iequals(fields_[read_idx].name, name)) {
            removed_bytes += fields_[read_idx].name.size() + fields_[read_idx].value.size();
        } else {
            if (write_idx != read_idx) {
                fields_[write_idx] = std::move(fields_[read_idx]);
            }
            ++write_idx;
        }
    }
    if (write_idx != fields_.size()) {
        fields_.erase(fields_.begin() + static_cast<std::ptrdiff_t>(write_idx), fields_.end());
        bytes_ -= removed_bytes;
    }
}

std::optional<std::string_view> Headers::first(std::string_view name) const& noexcept {
    for (const Header& entry : fields_) {
        if (ascii_iequals(entry.name, name)) {
            return std::string_view(entry.value);
        }
    }
    return std::nullopt;
}

std::vector<std::string_view> Headers::all(std::string_view name) const& {
    std::vector<std::string_view> result;
    for (const Header& entry : fields_) {
        if (ascii_iequals(entry.name, name)) {
            result.push_back(entry.value);
        }
    }
    return result;
}

} // namespace cx::http
