// SPDX-License-Identifier: Apache-2.0
#include "language_negotiation.hpp"

#include <cx/api/errors.hpp>

#include <algorithm>
#include <set>
#include <utility>

namespace cx::api {
namespace {

struct LanguageRange {
    std::string tag;
    unsigned q = 1000;
};

struct LanguageMatch {
    bool matched = false;
    int specificity = -1;
    unsigned q = 0;
    std::size_t prefix_length = 0;
};

constexpr bool is_ascii_alnum(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

constexpr char ascii_tolower(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

std::string ascii_lower(std::string_view value) {
    std::string out(value);
    for (char& c : out) {
        c = ascii_tolower(c);
    }
    return out;
}

bool ascii_iequals(std::string_view lhs, std::string_view rhs) noexcept {
    if (lhs.size() != rhs.size()) return false;
    for (std::size_t i = 0; i < lhs.size(); ++i) {
        if (ascii_tolower(lhs[i]) != ascii_tolower(rhs[i])) return false;
    }
    return true;
}

std::string_view trim_ows(std::string_view value) noexcept {
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) {
        value.remove_prefix(1);
    }
    while (!value.empty() && (value.back() == ' ' || value.back() == '\t')) {
        value.remove_suffix(1);
    }
    return value;
}

std::expected<unsigned, cx::http::NegotiationError> parse_quality(
    std::string_view value,
    std::size_t offset) {
    value = trim_ows(value);
    if (value == "0") return 0u;
    if (value == "1") return 1000u;
    if (value.size() < 2 || value.size() > 5 ||
        (value[0] != '0' && value[0] != '1') || value[1] != '.') {
        return std::unexpected(cx::http::NegotiationError{
            cx::http::NegotiationErrorCode::invalid_quality, offset});
    }
    unsigned scaled = 0;
    unsigned factor = 100;
    for (std::size_t i = 2; i < value.size(); ++i) {
        if (value[i] < '0' || value[i] > '9') {
            return std::unexpected(cx::http::NegotiationError{
                cx::http::NegotiationErrorCode::invalid_quality, offset + i});
        }
        scaled += static_cast<unsigned>(value[i] - '0') * factor;
        factor /= 10;
    }
    if (value[0] == '1' && scaled != 0) {
        return std::unexpected(cx::http::NegotiationError{
            cx::http::NegotiationErrorCode::invalid_quality, offset});
    }
    return value[0] == '1' ? 1000u : scaled;
}

std::expected<std::vector<LanguageRange>, cx::http::NegotiationError> parse_accept_language(
    std::string_view input,
    cx::http::NegotiationOptions options) {
    if (input.size() > options.max_bytes) {
        return std::unexpected(cx::http::NegotiationError{
            cx::http::NegotiationErrorCode::too_many_bytes, options.max_bytes});
    }
    std::vector<LanguageRange> ranges;
    std::size_t pos = 0;
    while (pos < input.size()) {
        if (ranges.size() >= options.max_items) {
            return std::unexpected(cx::http::NegotiationError{
                cx::http::NegotiationErrorCode::too_many_items, pos});
        }
        auto end = input.find(',', pos);
        if (end == std::string_view::npos) end = input.size();
        const auto raw_item = input.substr(pos, end - pos);
        const auto item = trim_ows(raw_item);
        const auto base = static_cast<std::size_t>(item.data() - input.data());
        if (item.empty()) {
            return std::unexpected(cx::http::NegotiationError{
                cx::http::NegotiationErrorCode::invalid_syntax, base});
        }

        const auto semi = item.find(';');
        const auto range_spec = trim_ows(item.substr(0, semi));
        if (range_spec != "*" && !is_valid_language_tag(range_spec)) {
            return std::unexpected(cx::http::NegotiationError{
                cx::http::NegotiationErrorCode::invalid_syntax, base});
        }

        LanguageRange range{ascii_lower(range_spec), 1000u};
        bool got_q = false;
        auto cursor = semi;
        while (cursor != std::string_view::npos) {
            const auto param_at = base + cursor + 1;
            const auto next = item.find(';', cursor + 1);
            const auto param = trim_ows(item.substr(
                cursor + 1,
                next == std::string_view::npos ? item.size() - cursor - 1 : next - cursor - 1));
            const auto eq = param.find('=');
            if (eq == std::string_view::npos || got_q ||
                !ascii_iequals(trim_ows(param.substr(0, eq)), "q")) {
                return std::unexpected(cx::http::NegotiationError{
                    cx::http::NegotiationErrorCode::invalid_syntax, param_at});
            }
            const auto q_raw = param.substr(eq + 1);
            const auto q_trimmed = trim_ows(q_raw);
            const auto q_offset = static_cast<std::size_t>(q_trimmed.data() - input.data());
            auto q = parse_quality(q_trimmed, q_offset);
            if (!q) return std::unexpected(q.error());
            range.q = *q;
            got_q = true;
            cursor = next;
        }

        ranges.push_back(std::move(range));
        if (end < input.size() && end + 1 == input.size()) {
            return std::unexpected(cx::http::NegotiationError{
                cx::http::NegotiationErrorCode::invalid_syntax, end});
        }
        pos = end + (end < input.size() ? 1u : 0u);
    }
    return ranges;
}

LanguageMatch match_range(const LanguageRange& range, std::string_view lower_tag) noexcept {
    if (range.tag == "*") return {true, 0, range.q};
    if (lower_tag == range.tag) return {true, 2, range.q};
    if (lower_tag.size() > range.tag.size() &&
        lower_tag.compare(0, range.tag.size(), range.tag) == 0 &&
        lower_tag[range.tag.size()] == '-') {
        return {true, 1, range.q, range.tag.size()};
    }
    return {};
}

LanguageMatch best_match_for_tag(
    const std::vector<LanguageRange>& ranges,
    std::string_view tag) {
    const auto lower_tag = ascii_lower(tag);
    LanguageMatch best;
    for (const auto& range : ranges) {
        const auto candidate = match_range(range, lower_tag);
        if (candidate.matched &&
            (candidate.specificity > best.specificity ||
             (candidate.specificity == best.specificity &&
              (candidate.prefix_length > best.prefix_length ||
               (candidate.prefix_length == best.prefix_length && candidate.q > best.q))))) {
            best = candidate;
        }
    }
    return best;
}

cx::http::NegotiationReason language_reason(int specificity) noexcept {
    if (specificity == 2) return cx::http::NegotiationReason::exact_language;
    if (specificity == 1) return cx::http::NegotiationReason::language_prefix;
    return cx::http::NegotiationReason::language_unspecified;
}

AppError metadata_error(std::string detail) {
    return {AppErrorCode::invalid_metadata, std::move(detail), {}};
}

bool vary_accept_language(cx::http::Headers& headers) {
    for (auto field : headers.all("Vary")) {
        while (!field.empty()) {
            const auto comma = field.find(',');
            const auto token = trim_ows(field.substr(0, comma));
            if (token == "*" || ascii_iequals(token, "Accept-Language")) {
                return true;
            }
            if (comma == field.npos) break;
            field.remove_prefix(comma + 1);
        }
    }
    return headers.append("Vary", "Accept-Language").has_value();
}

cx::http::Response problem(unsigned status, std::string title, std::string detail) {
    cx::http::Problem p;
    p.status = status;
    p.title = std::move(title);
    p.detail = std::move(detail);
    return http_error_response(HttpError(std::move(p)));
}

void add_problem_response(RouteSpec& route, unsigned status, const char* description) {
    if (std::none_of(route.responses.begin(), route.responses.end(),
                     [status](const ResponseSpec& response) { return response.status == status; })) {
        route.responses.push_back({status, description,
            BodySpec{"application/problem+json", http_problem_schema(), true}});
    }
}

} // namespace

bool is_valid_language_tag(std::string_view tag) noexcept {
    if (tag.empty() || tag == "*") return false;
    if (tag.front() == '-' || tag.back() == '-') return false;
    std::size_t subtag_len = 0;
    for (char c : tag) {
        if (c == '-') {
            if (subtag_len == 0) return false;
            subtag_len = 0;
        } else if (is_ascii_alnum(c)) {
            ++subtag_len;
        } else {
            return false;
        }
    }
    return subtag_len > 0;
}

LanguageNegotiationResult negotiate_language(
    std::string_view accept_language,
    std::span<const std::string_view> available_languages,
    cx::http::NegotiationOptions options) {
    std::set<std::string> seen;
    for (std::size_t i = 0; i < available_languages.size(); ++i) {
        if (!is_valid_language_tag(available_languages[i]) ||
            !seen.insert(ascii_lower(available_languages[i])).second) {
            return {
                LanguageNegotiationStatus::invalid_representation,
                std::nullopt,
                0,
                cx::http::NegotiationReason::no_language_preference,
                cx::http::NegotiationError{cx::http::NegotiationErrorCode::invalid_variant, i},
            };
        }
    }

    if (accept_language.empty()) {
        if (available_languages.empty()) {
            return {LanguageNegotiationStatus::unacceptable, std::nullopt, 0,
                    cx::http::NegotiationReason::no_language_preference, std::nullopt};
        }
        return {LanguageNegotiationStatus::matched, 0, 1000,
                cx::http::NegotiationReason::no_language_preference, std::nullopt};
    }

    auto parsed = parse_accept_language(accept_language, options);
    if (!parsed) {
        return {LanguageNegotiationStatus::malformed, std::nullopt, 0,
                cx::http::NegotiationReason::no_language_preference, parsed.error()};
    }
    if (available_languages.empty()) {
        return {LanguageNegotiationStatus::unacceptable, std::nullopt, 0,
                cx::http::NegotiationReason::no_language_preference, std::nullopt};
    }

    std::optional<std::size_t> best_index;
    unsigned best_q = 0;
    int best_spec = -1;
    for (std::size_t i = 0; i < available_languages.size(); ++i) {
        const auto m = best_match_for_tag(*parsed, available_languages[i]);
        if (!m.matched || m.q == 0) continue;
        if (!best_index || m.q > best_q || (m.q == best_q && m.specificity > best_spec)) {
            best_index = i;
            best_q = m.q;
            best_spec = m.specificity;
        }
    }

    if (!best_index) {
        return {LanguageNegotiationStatus::unacceptable, std::nullopt, 0,
                cx::http::NegotiationReason::no_language_preference, std::nullopt};
    }
    return {LanguageNegotiationStatus::matched, best_index, best_q,
            language_reason(best_spec), std::nullopt};
}

LanguageNegotiationResult negotiate_language(
    const cx::http::Headers& headers,
    std::span<const std::string_view> available_languages,
    cx::http::NegotiationOptions options) {
    std::string combined;
    bool first = true;
    for (auto value : headers.all("Accept-Language")) {
        if (!first) {
            if (combined.size() >= options.max_bytes) {
                return {LanguageNegotiationStatus::malformed, std::nullopt, 0,
                        cx::http::NegotiationReason::no_language_preference,
                        cx::http::NegotiationError{
                            cx::http::NegotiationErrorCode::too_many_bytes, options.max_bytes}};
            }
            combined += ',';
        }
        first = false;
        if (value.size() > options.max_bytes - combined.size()) {
            return {LanguageNegotiationStatus::malformed, std::nullopt, 0,
                    cx::http::NegotiationReason::no_language_preference,
                    cx::http::NegotiationError{
                        cx::http::NegotiationErrorCode::too_many_bytes, options.max_bytes}};
        }
        combined += value;
    }
    return cx::api::negotiate_language(std::string_view(combined), available_languages, options);
}

LanguageNegotiationResult negotiate_language(
    const cx::http::Request& request,
    std::span<const std::string_view> available_languages,
    cx::http::NegotiationOptions options) {
    return negotiate_language(request.headers, available_languages, options);
}

bool apply_language_headers(
    cx::http::Response& response,
    std::string_view content_language) {
    if (!is_valid_language_tag(content_language)) return false;
    return response.headers.set("Content-Language", content_language).has_value() &&
           vary_accept_language(response.headers);
}

std::expected<language_detail::PreparedRoute, AppError> language_detail::prepare_language_route(
    RouteSpec route,
    std::vector<LanguageRepresentation> representations,
    unsigned status,
    std::string description,
    cx::http::NegotiationOptions options) {
    if (representations.empty() || status < 200 || status >= 300 ||
        status == 204 || status == 205 || description.empty() ||
        options.max_bytes == 0 || options.max_items == 0) {
        return std::unexpected(metadata_error("Invalid negotiated language response declaration"));
    }
    if (std::any_of(route.responses.begin(), route.responses.end(),
                    [status](const ResponseSpec& response) { return response.status == status; })) {
        return std::unexpected(metadata_error("Negotiated status is already declared"));
    }

    std::vector<std::string> available_languages;
    available_languages.reserve(representations.size());
    std::set<std::string> seen_languages;
    std::set<std::string> seen_media_types;
    ResponseSpec success{status, std::move(description), std::nullopt};

    for (auto& representation : representations) {
        if (!is_valid_language_tag(representation.language) || !representation.handler) {
            return std::unexpected(metadata_error("Invalid negotiated language representation"));
        }
        if (!seen_languages.insert(ascii_lower(representation.language)).second) {
            return std::unexpected(metadata_error("Duplicate negotiated language tag"));
        }
        if (representation.body.has_value()) {
            auto parsed = cx::http::MediaType::parse(representation.body->media_type);
            if (!parsed || parsed->type() == "*" || parsed->subtype() == "*" ||
                !parsed->parameters().empty() ||
                (!representation.body->schema.is<cx::json::object>() &&
                 !representation.body->schema.is<bool>())) {
                return std::unexpected(metadata_error("Invalid negotiated representation body"));
            }
            representation.body->media_type = parsed->essence();
            if (seen_media_types.insert(representation.body->media_type).second) {
                if (!success.body) {
                    success.body = *representation.body;
                } else {
                    success.additional_bodies.push_back(*representation.body);
                }
            }
        }
        available_languages.push_back(representation.language);
    }

    add_problem_response(route, 400, "Bad Request");
    add_problem_response(route, 406, "Not Acceptable");
    add_problem_response(route, 500, "Internal Server Error");
    success.headers.push_back(
        {"Vary", true, cx::json::object{{"type", "string"}}, "Accept-Language-dependent response"});
    success.headers.push_back(
        {"Content-Language", true, cx::json::object{{"type", "string"}}, "Negotiated response language tag"});
    route.responses.push_back(std::move(success));

    Handler handler = [representations = std::move(representations),
         available_languages = std::move(available_languages),
         status, options](const RequestContext& context) {
            std::vector<std::string_view> available_views;
            available_views.reserve(available_languages.size());
            for (const auto& tag : available_languages) {
                available_views.push_back(tag);
            }

            const auto selected = negotiate_language(context.request(), available_views, options);
            cx::http::Response response;
            if (selected.status == LanguageNegotiationStatus::malformed) {
                response = problem(400, "Bad Request", "Invalid Accept-Language header");
            } else if (selected.status == LanguageNegotiationStatus::unacceptable) {
                response = problem(
                    406, "Not Acceptable", "No declared language representation is acceptable");
            } else if (!selected.ok()) {
                response = internal_error_response();
            } else {
                const auto& representation = representations[*selected.index];
                try {
                    response = representation.handler(context);
                    if (response.status == status) {
                        if (!response.headers.set("Content-Language", representation.language)) {
                            response = internal_error_response();
                        } else if (representation.body &&
                                   !response.headers.set("Content-Type", representation.body->media_type)) {
                            response = internal_error_response();
                        }
                    }
                } catch (const HttpError& error) {
                    response = http_error_response(error);
                } catch (...) {
                    response = internal_error_response();
                }
            }
            if (!vary_accept_language(response.headers)) return internal_error_response();
            return response;
        };
    return PreparedRoute{std::move(route), std::move(handler)};
}

} // namespace cx::api
