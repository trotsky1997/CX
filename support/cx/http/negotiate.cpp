// SPDX-License-Identifier: Apache-2.0
#include "cx/http/negotiate.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <string>
#include <vector>

namespace cx::http {
namespace {
struct Range { std::string first, second; unsigned q = 1000; std::size_t order = 0; };
struct Match { bool yes = false; int specificity = -1; unsigned q = 0; };
constexpr bool token_char(unsigned char c) {
    return std::isalnum(c) || c == '!' || c == '#' || c == '$' || c == '%' || c == '&' || c == '\'' || c == '*' || c == '+' || c == '-' || c == '.' || c == '^' || c == '_' || c == '`' || c == '|' || c == '~';
}
std::string lower(std::string_view s) {
    std::string out(s); for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return out;
}
std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    return s;
}
Result<unsigned, NegotiationError> quality(std::string_view s, std::size_t at) {
    s = trim(s);
    if (s == "0") return 0u; if (s == "1") return 1000u;
    if (s.size() < 2 || (s[0] != '0' && s[0] != '1') || s[1] != '.') return std::unexpected(NegotiationError{NegotiationErrorCode::invalid_quality, at});
    unsigned n = 0, scale = 100;
    if (s.size() > 5) return std::unexpected(NegotiationError{NegotiationErrorCode::invalid_quality, at});
    for (std::size_t i = 2; i < s.size(); ++i) {
        if (s[i] < '0' || s[i] > '9') return std::unexpected(NegotiationError{NegotiationErrorCode::invalid_quality, at + i});
        n += static_cast<unsigned>(s[i] - '0') * scale; scale /= 10;
    }
    if (s[0] == '1' && n) return std::unexpected(NegotiationError{NegotiationErrorCode::invalid_quality, at});
    return s[0] == '1' ? 1000u : n;
}
Result<std::vector<Range>, NegotiationError> parse(std::string_view input, bool media, NegotiationOptions opt) {
    if (input.empty()) return std::unexpected(NegotiationError{NegotiationErrorCode::empty_input, 0});
    if (input.size() > opt.max_bytes) return std::unexpected(NegotiationError{NegotiationErrorCode::too_many_bytes, opt.max_bytes});
    std::vector<Range> out; std::size_t pos = 0;
    while (pos < input.size()) {
        if (out.size() >= opt.max_items) return std::unexpected(NegotiationError{NegotiationErrorCode::too_many_items, pos});
        auto end = input.find(',', pos); if (end == std::string_view::npos) end = input.size();
        auto item = trim(input.substr(pos, end - pos)); const auto base = pos + static_cast<std::size_t>(item.data() - input.data());
        if (item.empty()) return std::unexpected(NegotiationError{NegotiationErrorCode::invalid_syntax, base});
        auto semi = item.find(';'); auto spec = trim(item.substr(0, semi)); Range r; r.order = out.size();
        if (media) {
            auto slash = spec.find('/'); if (slash == std::string_view::npos || spec.find('/', slash + 1) != std::string_view::npos) return std::unexpected(NegotiationError{NegotiationErrorCode::invalid_syntax, base});
            auto a = spec.substr(0, slash), b = spec.substr(slash + 1);
            if ((a != "*" && (a.empty() || !std::all_of(a.begin(), a.end(), token_char))) || (b != "*" && (b.empty() || !std::all_of(b.begin(), b.end(), token_char))) || (a == "*" && b != "*")) return std::unexpected(NegotiationError{NegotiationErrorCode::invalid_syntax, base});
            r.first = lower(a); r.second = lower(b);
        } else {
            if (spec != "*" && (spec.empty() || spec.front() == '-' || spec.back() == '-' || !std::all_of(spec.begin(), spec.end(), [](unsigned char c) { return std::isalnum(c) || c == '-'; }))) return std::unexpected(NegotiationError{NegotiationErrorCode::invalid_syntax, base});
            r.first = lower(spec);
        }
        bool got_q = false;
        while (semi != std::string_view::npos) {
            const auto param_at = base + semi + 1; auto next = item.find(';', semi + 1); auto p = trim(item.substr(semi + 1, next == std::string_view::npos ? item.size() - semi - 1 : next - semi - 1));
            auto eq = p.find('='); if (eq == std::string_view::npos || lower(trim(p.substr(0, eq))) != "q" || got_q) return std::unexpected(NegotiationError{NegotiationErrorCode::invalid_syntax, param_at});
            auto q = quality(p.substr(eq + 1), param_at + eq + 1); if (!q) return std::unexpected(q.error()); r.q = *q; got_q = true; semi = next;
        }
        out.push_back(std::move(r)); pos = end + (end < input.size());
    }
    return out;
}
Match media_match(const Range& r, const MediaType& v) {
    if (r.first == "*" && r.second == "*") return {true, 0, r.q};
    if (r.first != v.type()) return {};
    if (r.second == "*") return {true, 1, r.q};
    if (r.second == v.subtype()) return {true, 2, r.q};
    return {};
}
Match lang_match(const Range& r, std::string_view value) {
    if (r.first == "*") return {true, 0, r.q};
    auto v = lower(value); if (v == r.first) return {true, 2, r.q};
    if (v.size() > r.first.size() && v.compare(0, r.first.size(), r.first) == 0 && v[r.first.size()] == '-') return {true, 1, r.q};
    return {};
}
Match best(const std::vector<Range>& ranges, const MediaType& v) {
    Match m; for (const auto& r : ranges) { auto x = media_match(r, v); if (x.yes && (x.specificity > m.specificity || (x.specificity == m.specificity && x.q > m.q))) m = x; } return m;
}
Match best_lang(const std::vector<Range>& ranges, std::string_view v) {
    Match m; for (const auto& r : ranges) { auto x = lang_match(r, v); if (x.yes && (x.specificity > m.specificity || (x.specificity == m.specificity && x.q > m.q))) m = x; } return m;
}
NegotiationReason media_reason(int s) { return s == 2 ? NegotiationReason::exact_media_type : s == 1 ? NegotiationReason::media_subtype_wildcard : NegotiationReason::any_media_type; }
}

Result<std::optional<NegotiatedVariant>, NegotiationError> negotiate_media(std::string_view accept, std::span<const MediaType> available, NegotiationOptions options) {
    if (accept.empty()) { if (available.empty()) return std::optional<NegotiatedVariant>{}; return std::optional<NegotiatedVariant>{NegotiatedVariant{0, NegotiationReason::any_media_type, NegotiationReason::no_language_preference, 1000}}; }
    auto rs = parse(accept, true, options); if (!rs) return std::unexpected(rs.error());
    std::optional<NegotiatedVariant> out; int best_spec = -1;
    for (std::size_t i = 0; i < available.size(); ++i) { if (available[i].empty()) return std::unexpected(NegotiationError{NegotiationErrorCode::invalid_variant, i}); auto m = best(*rs, available[i]); if (!m.yes || m.q == 0) continue; if (!out || m.q > out->quality || (m.q == out->quality && m.specificity > best_spec)) { out = NegotiatedVariant{i, media_reason(m.specificity), NegotiationReason::no_language_preference, m.q}; best_spec = m.specificity; } }
    return out;
}
Result<std::optional<NegotiatedVariant>, NegotiationError> negotiate_language(std::string_view accept_language, std::span<const std::string_view> available, NegotiationOptions options) {
    if (accept_language.empty()) { if (available.empty()) return std::optional<NegotiatedVariant>{}; return std::optional<NegotiatedVariant>{NegotiatedVariant{0, NegotiationReason::any_media_type, NegotiationReason::no_language_preference, 1000}}; }
    auto rs = parse(accept_language, false, options); if (!rs) return std::unexpected(rs.error()); std::optional<NegotiatedVariant> out; int best_spec = -1;
    for (std::size_t i = 0; i < available.size(); ++i) { auto m = best_lang(*rs, available[i]); if (!m.yes || m.q == 0) continue; if (!out || m.q > out->quality || (m.q == out->quality && m.specificity > best_spec)) { out = NegotiatedVariant{i, NegotiationReason::any_media_type, m.specificity == 2 ? NegotiationReason::exact_language : m.specificity == 1 ? NegotiationReason::language_prefix : NegotiationReason::language_unspecified, m.q}; best_spec = m.specificity; } }
    return out;
}
Result<std::optional<NegotiatedVariant>, NegotiationError> negotiate(std::string_view accept, std::string_view accept_language, std::span<const MediaVariant> available, NegotiationOptions options) {
    auto mr = accept.empty() ? Result<std::vector<Range>, NegotiationError>(std::vector<Range>{}) : parse(accept, true, options); if (!mr) return std::unexpected(mr.error());
    auto lr = accept_language.empty() ? Result<std::vector<Range>, NegotiationError>(std::vector<Range>{}) : parse(accept_language, false, options); if (!lr) return std::unexpected(lr.error());
    std::optional<NegotiatedVariant> out; int best_ms = -1, best_ls = -1;
    for (std::size_t i = 0; i < available.size(); ++i) {
        const auto& v = available[i]; if (v.media_type.empty()) return std::unexpected(NegotiationError{NegotiationErrorCode::invalid_variant, i});
        Match m = accept.empty() ? Match{true, 0, 1000} : best(mr.value(), v.media_type);
        Match l = accept_language.empty() ? Match{true, 0, 1000} : best_lang(lr.value(), v.language);
        if (!m.yes || !l.yes || m.q == 0 || l.q == 0) continue;
        const unsigned q = (m.q * l.q) / 1000;
        if (!out || q > out->quality || (q == out->quality && (m.specificity > best_ms || (m.specificity == best_ms && l.specificity > best_ls)))) {
            out = NegotiatedVariant{i, media_reason(m.specificity), accept_language.empty() ? NegotiationReason::no_language_preference : l.specificity == 2 ? NegotiationReason::exact_language : l.specificity == 1 ? NegotiationReason::language_prefix : NegotiationReason::language_unspecified, q}; best_ms = m.specificity; best_ls = l.specificity;
        }
    }
    return out;
}
} // namespace cx::http
