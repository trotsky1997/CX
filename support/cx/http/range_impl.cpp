// SPDX-License-Identifier: Apache-2.0

#ifndef CX_HTTP_BUILDING_MODULE
#include "cx/http/range.hpp"
#endif

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <variant>
#include <vector>

namespace cx::http {
namespace {

constexpr bool is_ows(char ch) noexcept {
    return ch == ' ' || ch == '\t';
}

constexpr bool is_tchar(char ch) noexcept {
    const auto u = static_cast<unsigned char>(ch);
    if ((u >= '0' && u <= '9') || (u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z')) {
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

constexpr bool is_valid_field_content_char(char ch) noexcept {
    const auto u = static_cast<unsigned char>(ch);
    return u == 0x09 || (u >= 0x20 && u != 0x7F);
}

constexpr std::string_view trim_ows(std::string_view sv) noexcept {
    while (!sv.empty() && is_ows(sv.front())) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && is_ows(sv.back())) {
        sv.remove_suffix(1);
    }
    return sv;
}

constexpr std::string_view trim_trailing_ows(std::string_view sv) noexcept {
    while (!sv.empty() && is_ows(sv.back())) {
        sv.remove_suffix(1);
    }
    return sv;
}

constexpr char ascii_tolower(char ch) noexcept {
    if (ch >= 'A' && ch <= 'Z') {
        return static_cast<char>(ch - 'A' + 'a');
    }
    return ch;
}

constexpr bool ascii_iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (ascii_tolower(a[i]) != ascii_tolower(b[i])) {
            return false;
        }
    }
    return true;
}

enum class UintParseStatus {
    ok,
    invalid_syntax,
    overflow,
};

struct UintParseResult {
    UintParseStatus status = UintParseStatus::invalid_syntax;
    std::uint64_t value = 0;
};

UintParseResult parse_u64(std::string_view digits) noexcept {
    if (digits.empty()) {
        return {UintParseStatus::invalid_syntax, 0};
    }
    for (char ch : digits) {
        if (ch < '0' || ch > '9') {
            return {UintParseStatus::invalid_syntax, 0};
        }
    }
    std::uint64_t val = 0;
    const char* begin = digits.data();
    const char* end = begin + digits.size();
    auto [ptr, ec] = std::from_chars(begin, end, val, 10);
    if (ec == std::errc::result_out_of_range) {
        return {UintParseStatus::overflow, 0};
    }
    if (ec != std::errc{} || ptr != end) {
        return {UintParseStatus::invalid_syntax, 0};
    }
    return {UintParseStatus::ok, val};
}

constexpr RangeParseError to_range_parse_error(UintParseStatus status) noexcept {
    return status == UintParseStatus::overflow
        ? RangeParseError::number_overflow
        : RangeParseError::invalid_syntax;
}

constexpr ContentRangeError to_content_range_error(UintParseStatus status) noexcept {
    return status == UintParseStatus::overflow
        ? ContentRangeError::number_overflow
        : ContentRangeError::invalid_syntax;
}

Result<ByteRangeSpec, RangeParseError> parse_single_spec(std::string_view spec) noexcept {
    const std::size_t dash_pos = spec.find('-');
    if (dash_pos == std::string_view::npos) {
        return std::unexpected(RangeParseError::invalid_syntax);
    }

    if (dash_pos == 0) {
        const auto suffix_parsed = parse_u64(spec.substr(1));
        if (suffix_parsed.status != UintParseStatus::ok) {
            return std::unexpected(to_range_parse_error(suffix_parsed.status));
        }
        return ByteRangeSpec{SuffixByteRange{.length = suffix_parsed.value}};
    }

    const auto first_parsed = parse_u64(spec.substr(0, dash_pos));
    if (first_parsed.status != UintParseStatus::ok) {
        return std::unexpected(to_range_parse_error(first_parsed.status));
    }

    const std::string_view last_part = spec.substr(dash_pos + 1);
    if (last_part.empty()) {
        return ByteRangeSpec{OpenByteRange{.first = first_parsed.value}};
    }

    const auto last_parsed = parse_u64(last_part);
    if (last_parsed.status != UintParseStatus::ok) {
        return std::unexpected(to_range_parse_error(last_parsed.status));
    }
    if (first_parsed.value > last_parsed.value) {
        return std::unexpected(RangeParseError::invalid_range);
    }
    return ByteRangeSpec{ClosedByteRange{
        .first = first_parsed.value,
        .last = last_parsed.value,
    }};
}

void append_u64(std::string& out, std::uint64_t value) {
    char buf[32]{};
    auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), value, 10);
    if (ec == std::errc{}) {
        out.append(buf, static_cast<std::size_t>(ptr - buf));
    }
}

} // namespace

Result<ByteRangeSet, RangeParseError> parse_range(
    std::string_view header_value,
    RangeOptions options) {
    if (header_value.size() > options.max_header_bytes) {
        return std::unexpected(RangeParseError::too_many_bytes);
    }

    const std::string_view trimmed = trim_ows(header_value);
    if (trimmed.empty()) {
        return std::unexpected(RangeParseError::invalid_syntax);
    }

    const std::size_t eq_pos = trimmed.find('=');
    if (eq_pos == std::string_view::npos || eq_pos == 0) {
        return std::unexpected(RangeParseError::invalid_syntax);
    }

    const std::string_view unit = trimmed.substr(0, eq_pos);
    for (char ch : unit) {
        if (!is_tchar(ch)) {
            return std::unexpected(RangeParseError::invalid_syntax);
        }
    }

    const std::string_view range_set = trimmed.substr(eq_pos + 1);
    if (range_set.empty()) {
        return std::unexpected(RangeParseError::invalid_syntax);
    }

    if (!ascii_iequals(unit, "bytes")) {
        for (char ch : range_set) {
            if (!is_valid_field_content_char(ch)) {
                return std::unexpected(RangeParseError::invalid_syntax);
            }
        }
        if (trim_ows(range_set).empty()) {
            return std::unexpected(RangeParseError::invalid_syntax);
        }
        return std::unexpected(RangeParseError::unsupported_unit);
    }

    ByteRangeSet result;
    std::size_t pos = 0;
    while (true) {
        const std::size_t comma_pos = range_set.find(',', pos);
        const std::string_view raw_elem = (comma_pos == std::string_view::npos)
            ? range_set.substr(pos)
            : range_set.substr(pos, comma_pos - pos);

        const std::string_view elem = trim_trailing_ows(raw_elem);
        if (elem.empty()) {
            return std::unexpected(RangeParseError::invalid_syntax);
        }

        if (result.specs.size() >= options.max_ranges) {
            return std::unexpected(RangeParseError::too_many_ranges);
        }

        auto spec = parse_single_spec(elem);
        if (!spec) {
            return std::unexpected(spec.error());
        }
        result.specs.push_back(*spec);

        if (comma_pos == std::string_view::npos) {
            break;
        }
        pos = comma_pos + 1;
        while (pos < range_set.size() && is_ows(range_set[pos])) {
            ++pos;
        }
        if (pos == range_set.size()) {
            return std::unexpected(RangeParseError::invalid_syntax);
        }
    }

    return result;
}

Result<std::optional<ResolvedByteRange>, RangeResolveError> resolve_range_spec(
    const ByteRangeSpec& spec,
    std::uint64_t representation_size) {
    if (const auto* closed = std::get_if<ClosedByteRange>(&spec)) {
        if (closed->first > closed->last) {
            return std::unexpected(RangeResolveError::invalid_range);
        }
        if (representation_size == 0 || closed->first >= representation_size) {
            return std::optional<ResolvedByteRange>{std::nullopt};
        }
        const std::uint64_t start = closed->first;
        const std::uint64_t end_inclusive = std::min(closed->last, representation_size - 1);
        const std::uint64_t length = (end_inclusive - start) + 1;
        return std::optional<ResolvedByteRange>{ResolvedByteRange{
            .start = start,
            .end_inclusive = end_inclusive,
            .length = length,
        }};
    }

    if (const auto* open = std::get_if<OpenByteRange>(&spec)) {
        if (representation_size == 0 || open->first >= representation_size) {
            return std::optional<ResolvedByteRange>{std::nullopt};
        }
        const std::uint64_t start = open->first;
        const std::uint64_t end_inclusive = representation_size - 1;
        const std::uint64_t length = (end_inclusive - start) + 1;
        return std::optional<ResolvedByteRange>{ResolvedByteRange{
            .start = start,
            .end_inclusive = end_inclusive,
            .length = length,
        }};
    }

    const auto& suffix = std::get<SuffixByteRange>(spec);
    if (representation_size == 0 || suffix.length == 0) {
        return std::optional<ResolvedByteRange>{std::nullopt};
    }
    const std::uint64_t length = std::min(suffix.length, representation_size);
    const std::uint64_t start = representation_size - length;
    const std::uint64_t end_inclusive = representation_size - 1;
    return std::optional<ResolvedByteRange>{ResolvedByteRange{
        .start = start,
        .end_inclusive = end_inclusive,
        .length = length,
    }};
}

Result<ResolvedByteRanges, RangeResolveError> resolve_ranges(
    const ByteRangeSet& range_set,
    std::uint64_t representation_size) {
    if (range_set.specs.empty()) {
        return std::unexpected(RangeResolveError::empty_range_set);
    }

    ResolvedByteRanges out;
    out.representation_size = representation_size;
    out.ranges.reserve(range_set.specs.size());

    for (const ByteRangeSpec& spec : range_set.specs) {
        auto resolved = resolve_range_spec(spec, representation_size);
        if (!resolved) {
            return std::unexpected(resolved.error());
        }
        if (resolved->has_value()) {
            out.ranges.push_back(**resolved);
        } else {
            ++out.unsatisfiable_count;
        }
    }

    out.status = out.ranges.empty()
        ? RangeSatisfaction::unsatisfiable
        : RangeSatisfaction::satisfiable;
    return out;
}

Result<ResolvedByteRanges, RangeParseError> parse_and_resolve_range(
    std::string_view header_value,
    std::uint64_t representation_size,
    RangeOptions options) {
    auto parsed = parse_range(header_value, options);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    auto resolved = resolve_ranges(*parsed, representation_size);
    if (!resolved) {
        return std::unexpected(RangeParseError::invalid_range);
    }
    return *resolved;
}

Result<ContentRange, ContentRangeError> parse_content_range(
    std::string_view header_value,
    std::size_t max_bytes) {
    if (header_value.size() > max_bytes) {
        return std::unexpected(ContentRangeError::too_many_bytes);
    }

    const std::string_view trimmed = trim_ows(header_value);
    if (trimmed.empty()) {
        return std::unexpected(ContentRangeError::invalid_syntax);
    }

    const std::size_t sp_pos = trimmed.find(' ');
    if (sp_pos == std::string_view::npos || sp_pos == 0) {
        return std::unexpected(ContentRangeError::invalid_syntax);
    }

    const std::string_view unit = trimmed.substr(0, sp_pos);
    for (char ch : unit) {
        if (!is_tchar(ch)) {
            return std::unexpected(ContentRangeError::invalid_syntax);
        }
    }

    const std::string_view body = trimmed.substr(sp_pos + 1);
    if (body.empty()) {
        return std::unexpected(ContentRangeError::invalid_syntax);
    }

    if (!ascii_iequals(unit, "bytes")) {
        for (char ch : body) {
            if (!is_valid_field_content_char(ch)) {
                return std::unexpected(ContentRangeError::invalid_syntax);
            }
        }
        if (trim_ows(body).empty()) {
            return std::unexpected(ContentRangeError::invalid_syntax);
        }
        return std::unexpected(ContentRangeError::unsupported_unit);
    }

    if (body.starts_with("*/")) {
        const auto total_parsed = parse_u64(body.substr(2));
        if (total_parsed.status != UintParseStatus::ok) {
            return std::unexpected(to_content_range_error(total_parsed.status));
        }
        return ContentRange::unsatisfied(total_parsed.value);
    }

    const std::size_t dash_pos = body.find('-');
    if (dash_pos == std::string_view::npos || dash_pos == 0) {
        return std::unexpected(ContentRangeError::invalid_syntax);
    }
    const std::size_t slash_pos = body.find('/', dash_pos + 1);
    if (slash_pos == std::string_view::npos || slash_pos == dash_pos + 1) {
        return std::unexpected(ContentRangeError::invalid_syntax);
    }

    const auto first_parsed = parse_u64(body.substr(0, dash_pos));
    if (first_parsed.status != UintParseStatus::ok) {
        return std::unexpected(to_content_range_error(first_parsed.status));
    }

    const auto last_parsed = parse_u64(body.substr(dash_pos + 1, slash_pos - (dash_pos + 1)));
    if (last_parsed.status != UintParseStatus::ok) {
        return std::unexpected(to_content_range_error(last_parsed.status));
    }

    const std::string_view total_part = body.substr(slash_pos + 1);
    std::optional<std::uint64_t> total_length;
    if (total_part != "*") {
        const auto total_parsed = parse_u64(total_part);
        if (total_parsed.status != UintParseStatus::ok) {
            return std::unexpected(to_content_range_error(total_parsed.status));
        }
        total_length = total_parsed.value;
    }

    if (first_parsed.value > last_parsed.value) {
        return std::unexpected(ContentRangeError::invalid_range);
    }
    if (total_length.has_value() && (*total_length == 0 || last_parsed.value >= *total_length)) {
        return std::unexpected(ContentRangeError::invalid_range);
    }

    return ContentRange::satisfied(first_parsed.value, last_parsed.value, total_length);
}

Result<std::string, ContentRangeError> format_content_range(const ContentRange& value) {
    if (value.is_unsatisfiable) {
        if (!value.complete_length.has_value()) {
            return std::unexpected(ContentRangeError::invalid_range);
        }
        return format_unsatisfied_content_range(*value.complete_length);
    }

    if (value.first > value.last) {
        return std::unexpected(ContentRangeError::invalid_range);
    }
    if (value.complete_length.has_value()
        && (*value.complete_length == 0 || value.last >= *value.complete_length)) {
        return std::unexpected(ContentRangeError::invalid_range);
    }

    std::string out;
    out.reserve(48);
    out.append("bytes ");
    append_u64(out, value.first);
    out.push_back('-');
    append_u64(out, value.last);
    out.push_back('/');
    if (value.complete_length.has_value()) {
        append_u64(out, *value.complete_length);
    } else {
        out.push_back('*');
    }
    return out;
}

Result<std::string, ContentRangeError> format_content_range(
    const ResolvedByteRange& range,
    std::optional<std::uint64_t> complete_length) {
    if (range.start > range.end_inclusive || range.length == 0) {
        return std::unexpected(ContentRangeError::invalid_range);
    }
    if (range.end_inclusive - range.start != range.length - 1) {
        return std::unexpected(ContentRangeError::invalid_range);
    }
    return format_content_range(
        ContentRange::satisfied(range.start, range.end_inclusive, complete_length));
}

std::string format_unsatisfied_content_range(std::uint64_t complete_length) {
    std::string out;
    out.reserve(32);
    out.append("bytes */");
    append_u64(out, complete_length);
    return out;
}

} // namespace cx::http
