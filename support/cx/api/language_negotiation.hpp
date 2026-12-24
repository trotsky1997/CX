// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/app.hpp>
#include <cx/http/negotiate.hpp>

#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::api {

enum class LanguageNegotiationStatus {
    matched,
    malformed,
    unacceptable,
    invalid_representation,
};

struct LanguageNegotiationResult {
    LanguageNegotiationStatus status = LanguageNegotiationStatus::unacceptable;
    std::optional<std::size_t> index;
    unsigned quality = 0;
    cx::http::NegotiationReason reason = cx::http::NegotiationReason::no_language_preference;
    std::optional<cx::http::NegotiationError> error;

    [[nodiscard]] constexpr bool ok() const noexcept {
        return status == LanguageNegotiationStatus::matched && index.has_value();
    }

    [[nodiscard]] constexpr unsigned http_status() const noexcept {
        switch (status) {
        case LanguageNegotiationStatus::matched:
            return 200;
        case LanguageNegotiationStatus::malformed:
            return 400;
        case LanguageNegotiationStatus::unacceptable:
            return 406;
        case LanguageNegotiationStatus::invalid_representation:
            return 500;
        }
        return 500;
    }

    friend bool operator==(const LanguageNegotiationResult&, const LanguageNegotiationResult&) = default;
};

// Validates a concrete BCP 47-style representation language tag (non-empty,
// ASCII alphanumeric subtags separated by single hyphens, not wildcard '*').
[[nodiscard]] bool is_valid_language_tag(std::string_view tag) noexcept;

// Negotiates an HTTP Accept-Language header value against explicitly supplied
// local representation language tags, supporting q-values, '*', case-insensitive
// matching, and basic language prefix fallback (e.g. 'en' matches 'en-US').
[[nodiscard]] LanguageNegotiationResult negotiate_language(
    std::string_view accept_language,
    std::span<const std::string_view> available_languages,
    cx::http::NegotiationOptions options = {});

[[nodiscard]] LanguageNegotiationResult negotiate_language(
    const cx::http::Headers& headers,
    std::span<const std::string_view> available_languages,
    cx::http::NegotiationOptions options = {});

[[nodiscard]] LanguageNegotiationResult negotiate_language(
    const cx::http::Request& request,
    std::span<const std::string_view> available_languages,
    cx::http::NegotiationOptions options = {});

// Sets Content-Language and appends Vary: Accept-Language if not already covered.
[[nodiscard]] bool apply_language_headers(
    cx::http::Response& response,
    std::string_view content_language);

struct LanguageRepresentation {
    std::string language;
    std::optional<BodySpec> body;
    Handler handler;
};

// Registers a single route with multiple explicitly declared language
// representations. Chooses one using the request's Accept-Language field.
// Successful responses receive Content-Language and Vary: Accept-Language;
// malformed/unacceptable requests receive Problem Details (400/406) with Vary.
namespace language_detail {
struct PreparedRoute {
    RouteSpec spec;
    Handler handler;
};
std::expected<PreparedRoute, AppError> prepare_language_route(
    RouteSpec route,
    std::vector<LanguageRepresentation> representations,
    unsigned status,
    std::string description,
    cx::http::NegotiationOptions options);
} // namespace language_detail

template<class Application>
std::expected<void, AppError> add_language_negotiated(
    Application& app, RouteSpec route,
    std::vector<LanguageRepresentation> representations,
    unsigned status = 200, std::string description = "OK",
    cx::http::NegotiationOptions options = {}) {
    auto prepared = language_detail::prepare_language_route(std::move(route),
        std::move(representations), status, std::move(description), options);
    if (!prepared) return std::unexpected(std::move(prepared.error()));
    return app.add(std::move(prepared->spec), std::move(prepared->handler));
}

} // namespace cx::api
