// SPDX-License-Identifier: Apache-2.0

#include "cx/http/accept_language.hpp"

#include <array>
#include <cassert>
#include <string_view>

using namespace cx::http;
using namespace std::literals;

int main() {
    {
        auto parsed = parse_accept_language(" EN-us ;q=0.875, fr, *;Q=0 ");
        assert(parsed);
        assert(parsed->size() == 3);
        assert((*parsed)[0].range == "EN-us");
        assert((*parsed)[0].quality == 875);
        assert((*parsed)[1].quality == 1000);
        assert((*parsed)[2].quality == 0);
    }
    {
        constexpr std::array available{"en"sv, "fr"sv, "de"sv};
        auto result = lookup_language("en;q=0, *;q=0.5", available);
        assert(result && *result);
        assert((**result).index == 1);
        assert((**result).quality == 500);
        auto none = lookup_language("*;q=0", available);
        assert(none && !*none);
    }
    {
        constexpr std::array available{"fr"sv, "EN"sv, "en-GB"sv};
        auto result = lookup_language("en-US;q=0.9, fr;q=0.4", available);
        assert(result && *result);
        assert((**result).index == 1);
        assert((**result).quality == 900);
        assert((**result).language_reason == NegotiationReason::language_prefix);
        auto exact = lookup_language("eN-gb", available);
        assert(exact && *exact);
        assert((**exact).index == 2);
        assert((**exact).language_reason == NegotiationReason::exact_language);
    }
    {
        constexpr std::array available{"en-US"sv, "en-GB"sv, "fr"sv};
        auto result = lookup_language("en-US;q=0, en;q=0.8", available);
        assert(result && *result);
        assert((**result).index == 1);
        auto denied = lookup_language("en;q=0, en-US;q=0.8", available);
        assert(denied && *denied);
        assert((**denied).index == 0);
    }
    {
        constexpr std::array available{"de-DE"sv, "de"sv};
        auto result = lookup_language("de-DE-x-goethe", available);
        assert(result && *result);
        assert((**result).index == 0);
        auto empty = lookup_language("", available);
        assert(empty && *empty);
        assert((**empty).index == 0);
    }
    {
        auto bad = parse_accept_language("en;q=1.001");
        assert(!bad && bad.error().code == NegotiationErrorCode::invalid_quality);
        auto precision = parse_accept_language("en;q=0.1234");
        assert(!precision && precision.error().code == NegotiationErrorCode::invalid_quality);
        auto syntax = parse_accept_language("en--US");
        assert(!syntax && syntax.error().code == NegotiationErrorCode::invalid_syntax);
        auto limit = parse_accept_language("en,fr", NegotiationOptions{8192, 1});
        assert(!limit && limit.error().code == NegotiationErrorCode::too_many_items);
        auto bytes = parse_accept_language("en", NegotiationOptions{1, 128});
        assert(!bytes && bytes.error().code == NegotiationErrorCode::too_many_bytes);
    }
}
