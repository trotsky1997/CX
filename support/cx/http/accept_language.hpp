#pragma once
// SPDX-License-Identifier: Apache-2.0

#ifndef CX_HTTP_BUILDING_MODULE
#include "cx/core/prelude.hpp"
#endif

#include "cx/http/negotiate.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace cx::http {

struct LanguagePreference {
    std::string range;
    unsigned quality = 1000;

    friend bool operator==(const LanguagePreference&, const LanguagePreference&) = default;
};

// Parses basic language ranges and HTTP qvalues. Quality is expressed in thousandths.
[[nodiscard]] Result<std::vector<LanguagePreference>, NegotiationError>
parse_accept_language(std::string_view input, NegotiationOptions options = {});

// RFC 4647 lookup with truncation of the requested language range.
[[nodiscard]] Result<std::optional<NegotiatedVariant>, NegotiationError>
lookup_language(std::string_view accept_language, std::span<const std::string_view> available,
                NegotiationOptions options = {});

} // namespace cx::http
