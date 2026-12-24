// SPDX-License-Identifier: Apache-2.0
#include "cx/http/negotiate.hpp"

#include <array>
#include <cassert>
#include <string_view>

using namespace cx::http;

int main() {
    auto json = MediaType::parse("application/json");
    auto html = MediaType::parse("text/html");
    auto xml = MediaType::parse("application/xml");
    assert(json && html && xml);
    const std::array media{*json, *html, *xml};

    auto selected = negotiate_media("text/*;q=0.8, application/json;q=1", media);
    assert(selected && selected->has_value() && selected->value().index == 0);
    assert(selected->value().media_reason == NegotiationReason::exact_media_type);

    auto excluded = negotiate_media("application/*;q=1, application/json;q=0", media);
    assert(excluded && excluded->has_value() && excluded->value().index == 2);

    const std::array<std::string_view, 3> languages{"fr-CA", "en", "en-GB"};
    auto language = negotiate_language("en;q=0.8, fr-CA;q=0.8", languages);
    assert(language && language->has_value() && language->value().index == 0);
    assert(language->value().language_reason == NegotiationReason::exact_language);

    const std::array variants{
        MediaVariant{*json, "en"},
        MediaVariant{*html, "fr-CA"},
        MediaVariant{*xml, "en-GB"},
    };
    auto combined = negotiate("application/*;q=0.9, text/html;q=0.7", "fr;q=1, en;q=0.5", variants);
    assert(combined && combined->has_value() && combined->value().index == 1);
    assert(combined->value().language_reason == NegotiationReason::language_prefix);

    auto none = negotiate_media("*/*;q=0", media);
    assert(none && !none->has_value());
    auto malformed = negotiate_language("en;q=1.2", languages);
    assert(!malformed && malformed.error().code == NegotiationErrorCode::invalid_quality);
}
