// SPDX-License-Identifier: Apache-2.0
#include <cx/api/language_negotiation.hpp>
#include <cassert>
#include <string_view>
#include <array>

int main() {
    using namespace cx::api;
    using namespace std::literals;
    const std::array only{"zh-Hant-TW"sv};
    auto blocked = negotiate_language("zh, zh-Hant;q=0", only);
    assert(blocked.status == LanguageNegotiationStatus::unacceptable);
    auto reordered = negotiate_language("zh-Hant;q=0, zh", only);
    assert(reordered.status == LanguageNegotiationStatus::unacceptable);
    auto positive = negotiate_language("zh;q=0, ZH-hant;q=0.5", only);
    assert(positive.ok() && positive.quality == 500);
    assert(positive.reason == cx::http::NegotiationReason::language_prefix);
    auto exact = negotiate_language("zh, zh-Hant;q=0, zh-Hant-TW;q=0.4", only);
    assert(exact.ok() && exact.quality == 400);
    assert(exact.reason == cx::http::NegotiationReason::exact_language);
    const std::array variants{"zh-Hant-TW"sv, "zh-Hans-CN"sv};
    auto second = negotiate_language("zh;q=0.8, zh-Hant;q=0.4", variants);
    assert(second.ok() && second.index == 1 && second.quality == 800);
    auto boundary = negotiate_language("zh-Han;q=0, zh;q=0.7", variants);
    assert(boundary.ok() && boundary.index == 0 && boundary.quality == 700);
}
