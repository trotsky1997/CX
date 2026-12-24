// SPDX-License-Identifier: Apache-2.0

#include "cx/http/accept_language.hpp"

#include <algorithm>
#include <cstddef>
#include <expected>
#include <numeric>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cx::http {
namespace {

constexpr bool alpha(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

constexpr bool digit(char c) noexcept { return c >= '0' && c <= '9'; }
constexpr bool ows(char c) noexcept { return c == ' ' || c == '\t'; }
constexpr char lower(char c) noexcept {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
}

bool equal_ci(std::string_view a, std::string_view b) noexcept {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(),
        [](char x, char y) { return lower(x) == lower(y); });
}

// Basic language ranges follow RFC 4647 section 2.1. Available tags use
// the same subtag syntax, with the wildcard reserved for ranges.
std::optional<std::size_t> invalid_tag(std::string_view tag) noexcept {
    if (tag.empty()) return 0;
    std::size_t start = 0;
    while (start < tag.size()) {
        std::size_t end = start;
        while (end < tag.size() && tag[end] != '-') {
            if (!(alpha(tag[end]) || (start != 0 && digit(tag[end])))) return end;
            if (end - start == 8) return end;
            ++end;
        }
        if (end == start) return start;
        if (end == tag.size()) return std::nullopt;
        start = end + 1;
        if (start == tag.size()) return end;
    }
    return std::nullopt;
}

bool prefix_match(std::string_view range, std::string_view tag) noexcept {
    return tag.size() >= range.size() && equal_ci(range, tag.substr(0, range.size())) &&
           (tag.size() == range.size() || tag[range.size()] == '-');
}

// RFC 4647 lookup removes the rightmost subtag and any singleton left at
// the end, so an extension introducer is never used as a lookup range.
std::string_view truncate_range(std::string_view range) noexcept {
    auto dash = range.rfind('-');
    if (dash == std::string_view::npos) return {};
    range = range.substr(0, dash);
    while (!range.empty()) {
        dash = range.rfind('-');
        const auto start = dash == std::string_view::npos ? 0 : dash + 1;
        if (range.size() - start != 1) break;
        if (dash == std::string_view::npos) return {};
        range = range.substr(0, dash);
    }
    return range;
}

std::size_t specificity(std::string_view range) noexcept {
    if (range == "*") return 0;
    return 1 + static_cast<std::size_t>(std::count(range.begin(), range.end(), '-'));
}

bool excluded(std::string_view tag, std::size_t matched_specificity,
              const std::vector<LanguagePreference>& preferences) noexcept {
    for (const auto& p : preferences) {
        if (p.quality != 0 || specificity(p.range) < matched_specificity) continue;
        if (p.range == "*" || prefix_match(p.range, tag)) return true;
    }
    return false;
}

} // namespace

Result<std::vector<LanguagePreference>, NegotiationError>
parse_accept_language(std::string_view input, NegotiationOptions options) {
    using E = NegotiationErrorCode;
    if (input.size() > options.max_bytes)
        return std::unexpected(NegotiationError{E::too_many_bytes, options.max_bytes});
    std::size_t pos = 0;
    auto skip_ows = [&] { while (pos < input.size() && ows(input[pos])) ++pos; };
    skip_ows();
    if (pos == input.size())
        return std::unexpected(NegotiationError{E::empty_input, pos});

    std::vector<LanguagePreference> result;
    while (pos < input.size()) {
        if (result.size() >= options.max_items)
            return std::unexpected(NegotiationError{E::too_many_items, pos});
        const auto start = pos;
        while (pos < input.size() && !ows(input[pos]) && input[pos] != ';' && input[pos] != ',') ++pos;
        const auto range = input.substr(start, pos - start);
        if (range != "*") {
            if (auto bad = invalid_tag(range))
                return std::unexpected(NegotiationError{E::invalid_syntax, start + *bad});
        }
        skip_ows();
        unsigned quality = 1000;
        if (pos < input.size() && input[pos] == ';') {
            ++pos;
            skip_ows();
            if (pos >= input.size() || lower(input[pos]) != 'q')
                return std::unexpected(NegotiationError{E::invalid_syntax, pos});
            ++pos;
            if (pos >= input.size() || input[pos] != '=')
                return std::unexpected(NegotiationError{E::invalid_syntax, pos});
            ++pos;
            const auto qstart = pos;
            while (pos < input.size() && !ows(input[pos]) && input[pos] != ',') ++pos;
            const auto q = input.substr(qstart, pos - qstart);
            if (q.empty() || (q[0] != '0' && q[0] != '1') ||
                (q.size() > 1 && (q[1] != '.' || q.size() > 5)))
                return std::unexpected(NegotiationError{E::invalid_quality, qstart});
            quality = q[0] == '1' ? 1000 : 0;
            unsigned place = 100;
            for (std::size_t i = 2; i < q.size(); ++i) {
                if (!digit(q[i]) || (q[0] == '1' && q[i] != '0'))
                    return std::unexpected(NegotiationError{E::invalid_quality, qstart + i});
                quality += static_cast<unsigned>(q[i] - '0') * place;
                place /= 10;
            }
            skip_ows();
        }
        result.push_back({std::string(range), quality});
        if (pos == input.size()) break;
        if (input[pos] != ',')
            return std::unexpected(NegotiationError{E::invalid_syntax, pos});
        ++pos;
        skip_ows();
        if (pos == input.size())
            return std::unexpected(NegotiationError{E::invalid_syntax, pos});
    }
    return result;
}

Result<std::optional<NegotiatedVariant>, NegotiationError>
lookup_language(std::string_view accept_language, std::span<const std::string_view> available,
                   NegotiationOptions options) {
    using E = NegotiationErrorCode;
    std::vector<LanguagePreference> preferences;
    const bool unconstrained = std::all_of(accept_language.begin(), accept_language.end(), ows);
    if (!unconstrained) {
        auto parsed = parse_accept_language(accept_language, options);
        if (!parsed) return std::unexpected(parsed.error());
        preferences = std::move(*parsed);
    } else if (accept_language.size() > options.max_bytes) {
        return std::unexpected(NegotiationError{E::too_many_bytes, options.max_bytes});
    }
    for (std::size_t i = 0; i < available.size(); ++i) {
        if (!available[i].empty() && invalid_tag(available[i]))
            return std::unexpected(NegotiationError{E::invalid_variant, i});
    }
    auto selected = [](std::size_t index, NegotiationReason reason, unsigned quality) {
        return std::optional<NegotiatedVariant>{NegotiatedVariant{
            index, NegotiationReason::any_media_type, reason, quality}};
    };
    if (unconstrained) {
        if (available.empty()) return std::optional<NegotiatedVariant>{};
        return selected(0, NegotiationReason::no_language_preference, 1000);
    }

    std::vector<std::size_t> order(preferences.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        return preferences[a].quality > preferences[b].quality;
    });
    for (const auto pindex : order) {
        const auto& p = preferences[pindex];
        if (p.quality == 0) continue;
        if (p.range == "*") {
            for (std::size_t i = 0; i < available.size(); ++i) {
                if (!excluded(available[i], 0, preferences))
                    return selected(i, available[i].empty() ? NegotiationReason::language_unspecified
                                                             : NegotiationReason::language_prefix, p.quality);
            }
            continue;
        }
        std::string_view range = p.range;
        while (!range.empty()) {
            const auto spec = specificity(range);
            // Prefer an exact tag at each lookup level, then retain server order.
            for (int pass = 0; pass < 2; ++pass) {
                for (std::size_t i = 0; i < available.size(); ++i) {
                    const bool exact = equal_ci(range, available[i]);
                    if ((pass == 0 ? exact : (!exact && prefix_match(range, available[i]))) &&
                        !excluded(available[i], spec, preferences)) {
                        const auto reason = equal_ci(p.range, available[i])
                            ? NegotiationReason::exact_language : NegotiationReason::language_prefix;
                        return selected(i, reason, p.quality);
                    }
                }
            }
            range = truncate_range(range);
        }
    }
    return std::optional<NegotiatedVariant>{};
}

} // namespace cx::http
