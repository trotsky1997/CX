// SPDX-License-Identifier: Apache-2.0
#include "cache_policy.hpp"

#include <algorithm>
#include <cctype>
#include <limits>

namespace cx::http {
namespace {

bool is_ows(char c) noexcept { return c == ' ' || c == '\t'; }
bool is_token_char(unsigned char c) noexcept {
    if (std::isalnum(c)) return true;
    switch (c) {
    case '!': case '#': case '$': case '%': case '&': case '\'': case '*':
    case '+': case '-': case '.': case '^': case '_': case '`': case '|': case '~':
        return true;
    default: return false;
    }
}
std::string lower_ascii(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}
void skip_ows(std::string_view s, std::size_t& p) {
    while (p < s.size() && is_ows(s[p])) ++p;
}
bool parse_delta(std::string_view s, std::uint64_t& n) noexcept {
    if (s.empty()) return false;
    n = 0;
    for (unsigned char c : s) {
        if (c < '0' || c > '9') return false;
        const auto digit = static_cast<std::uint64_t>(c - '0');
        if (n > (std::numeric_limits<std::uint64_t>::max() - digit) / 10) return false;
        n = n * 10 + digit;
    }
    return true;
}
CacheDirectiveKind kind_for(std::string_view name) noexcept {
    if (name == "no-cache") return CacheDirectiveKind::no_cache;
    if (name == "no-store") return CacheDirectiveKind::no_store;
    if (name == "max-age") return CacheDirectiveKind::max_age;
    if (name == "min-fresh") return CacheDirectiveKind::min_fresh;
    if (name == "s-maxage") return CacheDirectiveKind::s_maxage;
    if (name == "must-revalidate") return CacheDirectiveKind::must_revalidate;
    if (name == "immutable") return CacheDirectiveKind::immutable;
    return CacheDirectiveKind::extension;
}
std::uint64_t saturating_add(std::uint64_t a, std::uint64_t b) noexcept {
    const auto max = std::numeric_limits<std::uint64_t>::max();
    return b > max - a ? max : a + b;
}

} // namespace

bool CacheControl::has(CacheDirectiveKind kind) const noexcept {
    for (const auto& d : directives) if (d.kind == kind) return true;
    return false;
}
std::optional<std::uint64_t> CacheControl::delta(CacheDirectiveKind kind) const noexcept {
    for (const auto& d : directives) if (d.kind == kind && d.delta_seconds) return d.delta_seconds;
    return std::nullopt;
}

CacheDirectiveParse<CacheControl> parse_cache_control(std::string_view s) {
    if (s.size() > max_cache_control_bytes) return {{}, CacheDirectiveError::too_large};
    CacheControl result;
    std::size_t p = 0;
    skip_ows(s, p);
    while (p < s.size()) {
        if (result.directives.size() == max_cache_directives)
            return {{}, CacheDirectiveError::too_many_directives};
        const auto name_start = p;
        while (p < s.size() && is_token_char(static_cast<unsigned char>(s[p]))) ++p;
        if (p == name_start) return {{}, CacheDirectiveError::invalid_syntax};
        auto name = lower_ascii(s.substr(name_start, p - name_start));
        skip_ows(s, p);
        std::optional<std::string> value;
        if (p < s.size() && s[p] == '=') {
            ++p; skip_ows(s, p);
            if (p == s.size()) return {{}, CacheDirectiveError::invalid_syntax};
            if (s[p] == '"') {
                ++p; std::string decoded; bool closed = false;
                while (p < s.size()) {
                    unsigned char c = static_cast<unsigned char>(s[p++]);
                    if (c == '"') { closed = true; break; }
                    if (c == '\\') {
                        if (p == s.size()) return {{}, CacheDirectiveError::invalid_syntax};
                        c = static_cast<unsigned char>(s[p++]);
                    }
                    if (c < 0x20 || c == 0x7f) return {{}, CacheDirectiveError::invalid_syntax};
                    decoded.push_back(static_cast<char>(c));
                }
                if (!closed) return {{}, CacheDirectiveError::invalid_syntax};
                value = std::move(decoded);
            } else {
                const auto start = p;
                while (p < s.size() && is_token_char(static_cast<unsigned char>(s[p]))) ++p;
                if (p == start) return {{}, CacheDirectiveError::invalid_syntax};
                value = std::string(s.substr(start, p - start));
            }
            skip_ows(s, p);
        }
        const auto kind = kind_for(name);
        std::optional<std::uint64_t> delta;
        if (kind == CacheDirectiveKind::max_age || kind == CacheDirectiveKind::s_maxage ||
            kind == CacheDirectiveKind::min_fresh) {
            if (!value) return {{}, CacheDirectiveError::invalid_delta_seconds};
            std::uint64_t n;
            if (!parse_delta(*value, n)) return {{}, CacheDirectiveError::invalid_delta_seconds};
            delta = n;
            for (const auto& prior : result.directives) {
                if (prior.kind == kind && prior.delta_seconds != delta)
                    return {{}, CacheDirectiveError::conflicting_delta_seconds};
            }
        }
        result.directives.push_back({kind, std::move(name), std::move(value), delta});
        if (p == s.size()) break;
        if (s[p++] != ',') return {{}, CacheDirectiveError::invalid_syntax};
        skip_ows(s, p);
        if (p == s.size()) return {{}, CacheDirectiveError::invalid_syntax};
    }
    return {std::move(result), CacheDirectiveError::invalid_syntax};
}

CacheDirectiveParse<CacheControl> parse_cache_control(const Headers& headers) {
    CacheControl combined;
    for (const auto& field : headers.entries()) {
        if (lower_ascii(field.name) != "cache-control") continue;
        auto parsed = parse_cache_control(field.value);
        if (!parsed) return parsed;
        if (parsed.value->directives.size() > max_cache_directives - combined.directives.size())
            return {{}, CacheDirectiveError::too_many_directives};
        for (auto& d : parsed.value->directives) {
            if (d.delta_seconds) {
                for (const auto& prior : combined.directives)
                    if (prior.kind == d.kind && prior.delta_seconds != d.delta_seconds)
                        return {{}, CacheDirectiveError::conflicting_delta_seconds};
            }
            combined.directives.push_back(std::move(d));
        }
    }
    return {std::move(combined), CacheDirectiveError::invalid_syntax};
}

CacheFreshness calculate_cache_freshness(const CacheControl& response,
                                         const CacheFreshnessInput& in,
                                         const CacheControl* request) noexcept {
    CacheFreshness out;
    const auto max_age = response.delta(in.use == CacheUse::request
        ? CacheDirectiveKind::max_age : CacheDirectiveKind::s_maxage);
    const auto lifetime = in.use == CacheUse::response && max_age
        ? max_age : response.delta(CacheDirectiveKind::max_age);
    out.lifetime = lifetime.value_or(in.heuristic_lifetime.value_or(0));
    const auto reference_time = in.response_time.value_or(in.now);
    const auto apparent_age = in.date && reference_time > *in.date ? reference_time - *in.date : 0;
    std::uint64_t response_delay = 0;
    if (in.request_time && in.response_time && *in.response_time >= *in.request_time)
        response_delay = *in.response_time - *in.request_time;
    const auto corrected_age = std::max(apparent_age, saturating_add(in.age.value_or(0), response_delay));
    const auto resident_time = in.now > reference_time ? in.now - reference_time : 0;
    out.current_age = saturating_add(corrected_age, resident_time);
    out.freshness_remaining = out.current_age >= out.lifetime ? 0 : out.lifetime - out.current_age;
    out.cacheable = !response.has(CacheDirectiveKind::no_store) &&
                    !(request && request->has(CacheDirectiveKind::no_store));
    const auto request_max_age = request ? request->delta(CacheDirectiveKind::max_age) : std::nullopt;
    const auto request_min_fresh = request ? request->delta(CacheDirectiveKind::min_fresh) : std::nullopt;
    out.requires_revalidation = response.has(CacheDirectiveKind::no_cache) ||
        (request && request->has(CacheDirectiveKind::no_cache)) ||
        (request_max_age && out.current_age > *request_max_age) ||
        (request_min_fresh && out.freshness_remaining < *request_min_fresh) ||
        (out.current_age >= out.lifetime && response.has(CacheDirectiveKind::must_revalidate));
    out.immutable = response.has(CacheDirectiveKind::immutable);
    out.fresh = out.cacheable && !out.requires_revalidation && out.current_age < out.lifetime;
    return out;
}

} // namespace cx::http
