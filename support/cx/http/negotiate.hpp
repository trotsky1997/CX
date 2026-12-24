#pragma once
// SPDX-License-Identifier: Apache-2.0

#ifndef CX_HTTP_BUILDING_MODULE
#include "cx/core/prelude.hpp"
#endif

#include "cx/http/media.hpp"

#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string_view>

namespace cx::http {

enum class NegotiationErrorCode {
    empty_input,
    too_many_bytes,
    too_many_items,
    invalid_syntax,
    invalid_quality,
    invalid_variant,
};

struct NegotiationError {
    NegotiationErrorCode code = NegotiationErrorCode::invalid_syntax;
    std::size_t offset = 0;
    friend bool operator==(const NegotiationError&, const NegotiationError&) = default;
};

struct NegotiationOptions {
    std::size_t max_bytes = 8192;
    std::size_t max_items = 128;
};

struct MediaVariant {
    MediaType media_type;
    std::string_view language{};
};

enum class NegotiationReason {
    exact_media_type,
    media_subtype_wildcard,
    any_media_type,
    exact_language,
    language_prefix,
    language_unspecified,
    no_language_preference,
};

struct NegotiatedVariant {
    std::size_t index = 0;
    NegotiationReason media_reason = NegotiationReason::any_media_type;
    NegotiationReason language_reason = NegotiationReason::no_language_preference;
    unsigned quality = 1000;
    friend bool operator==(const NegotiatedVariant&, const NegotiatedVariant&) = default;
};

[[nodiscard]] Result<std::optional<NegotiatedVariant>, NegotiationError>
negotiate_media(std::string_view accept, std::span<const MediaType> available,
                NegotiationOptions options = {});

[[nodiscard]] Result<std::optional<NegotiatedVariant>, NegotiationError>
negotiate_language(std::string_view accept_language, std::span<const std::string_view> available,
                   NegotiationOptions options = {});

// A candidate must satisfy both supplied preferences. Empty preference fields mean
// that dimension is unconstrained. Ties retain the earliest available variant.
[[nodiscard]] Result<std::optional<NegotiatedVariant>, NegotiationError>
negotiate(std::string_view accept, std::string_view accept_language,
          std::span<const MediaVariant> available, NegotiationOptions options = {});

} // namespace cx::http
