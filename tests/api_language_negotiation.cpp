// SPDX-License-Identifier: Apache-2.0
#include <cx/api/language_negotiation.hpp>

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

void require(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

std::vector<std::string> header_values(const cx::http::Headers& headers, std::string_view name) {
    std::vector<std::string> values;
    for (auto value : headers.all(name)) {
        values.emplace_back(value);
    }
    return values;
}

void test_exact_and_case_insensitive_match() {
    const std::vector<std::string_view> available{"fr", "en-US", "de-CH"};
    const auto result = cx::api::negotiate_language("EN-us", available);
    require(result.ok(), "exact case-insensitive match should succeed");
    require(result.http_status() == 200, "matched status should be 200");
    require(result.index == 1, "en-US should be selected at index 1");
    require(result.quality == 1000, "default quality should be 1000");
    require(result.reason == cx::http::NegotiationReason::exact_language,
            "reason should be exact_language");
}

void test_qvalues_and_ties() {
    const std::vector<std::string_view> available{"de", "fr", "en"};
    const auto highest_q = cx::api::negotiate_language("en;q=0.7, fr;q=0.95, de;q=0.4", available);
    require(highest_q.ok() && highest_q.index == 1 && highest_q.quality == 950,
            "highest q-value should win");

    const auto tie = cx::api::negotiate_language("en;q=0.8, fr;q=0.8, de;q=0.8", available);
    require(tie.ok() && tie.index == 0 && tie.quality == 800,
            "equal quality and specificity should retain earliest representation");

    const auto zero_q_only = cx::api::negotiate_language("en;q=0", std::vector<std::string_view>{"en"});
    require(zero_q_only.status == cx::api::LanguageNegotiationStatus::unacceptable,
            "q=0 should make language unacceptable");
    require(zero_q_only.http_status() == 406, "unacceptable status should be 406");
}

void test_wildcard_and_basic_fallback() {
    const std::vector<std::string_view> regional{"fr-CA", "en-US"};
    const auto prefix = cx::api::negotiate_language("en", regional);
    require(prefix.ok() && prefix.index == 1,
            "primary language range 'en' should fall back to 'en-US'");
    require(prefix.reason == cx::http::NegotiationReason::language_prefix,
            "prefix fallback should report language_prefix");

    const std::vector<std::string_view> exact_vs_prefix{"en-US", "en"};
    const auto exact_wins = cx::api::negotiate_language("en;q=0.8", exact_vs_prefix);
    require(exact_wins.ok() && exact_wins.index == 1,
            "exact match should beat prefix match at equal q");
    require(exact_wins.reason == cx::http::NegotiationReason::exact_language,
            "exact winner should report exact_language");

    const std::vector<std::string_view> spec_override{"en-US", "en-GB"};
    const auto specific_q = cx::api::negotiate_language("en, en-GB;q=0.9", spec_override);
    require(specific_q.ok() && specific_q.index == 0 && specific_q.quality == 1000,
            "most specific range sets quality per variant");

    const std::vector<std::string_view> langs{"en", "fr"};
    const auto wildcard = cx::api::negotiate_language("en;q=0, *;q=0.5", langs);
    require(wildcard.ok() && wildcard.index == 1 && wildcard.quality == 500,
            "explicit q=0 should block wildcard match for 'en'");
    require(wildcard.reason == cx::http::NegotiationReason::language_unspecified,
            "wildcard match should report language_unspecified");
}

void test_empty_and_unacceptable_and_malformed() {
    const std::vector<std::string_view> langs{"en", "fr"};
    const auto no_pref = cx::api::negotiate_language("", langs);
    require(no_pref.ok() && no_pref.index == 0 && no_pref.quality == 1000,
            "empty Accept-Language means no preference and picks index 0");
    require(no_pref.reason == cx::http::NegotiationReason::no_language_preference,
            "empty Accept-Language should report no_language_preference");

    const auto no_match = cx::api::negotiate_language("ja, ko;q=0.9", langs);
    require(no_match.status == cx::api::LanguageNegotiationStatus::unacceptable,
            "non-matching languages should be unacceptable");
    require(no_match.http_status() == 406, "status should be 406");

    const auto narrower_range = cx::api::negotiate_language("en-US", langs);
    require(narrower_range.status == cx::api::LanguageNegotiationStatus::unacceptable,
            "RFC 4647 basic filtering does not match 'en-US' range to 'en' tag");

    for (std::string_view bad : {
             std::string_view{"   "},
             std::string_view{",en"},
             std::string_view{"en,"},
             std::string_view{"en, , fr"},
             std::string_view{"en--us"},
             std::string_view{"-en"},
             std::string_view{"en-"},
             std::string_view{"en_US"},
             std::string_view{"en;level=1"},
             std::string_view{"en;q=0.8;q=0.5"},
             std::string_view{"en;q=1.1"},
             std::string_view{"en;q=1.001"},
             std::string_view{"en;q=0.1234"},
             std::string_view{"en;q=abc"},
             std::string_view{"en;"},
         }) {
        const auto res = cx::api::negotiate_language(bad, langs);
        require(res.status == cx::api::LanguageNegotiationStatus::malformed,
                "malformed header must be rejected");
        require(res.http_status() == 400 && res.error.has_value(),
                "malformed result must carry 400 status and error detail");
    }

    cx::http::NegotiationOptions tight{.max_bytes = 5, .max_items = 1};
    const auto too_long = cx::api::negotiate_language("en-US, fr", langs, tight);
    require(too_long.status == cx::api::LanguageNegotiationStatus::malformed &&
                too_long.error &&
                too_long.error->code == cx::http::NegotiationErrorCode::too_many_bytes,
            "max_bytes limit should be enforced");

    tight.max_bytes = 64;
    const auto too_many = cx::api::negotiate_language("en, fr", langs, tight);
    require(too_many.status == cx::api::LanguageNegotiationStatus::malformed &&
                too_many.error &&
                too_many.error->code == cx::http::NegotiationErrorCode::too_many_items,
            "max_items limit should be enforced");
}

void test_invalid_representations_and_headers() {
    const auto wildcard_rep = cx::api::negotiate_language(
        "en", std::vector<std::string_view>{"*"});
    require(wildcard_rep.status == cx::api::LanguageNegotiationStatus::invalid_representation,
            "'*' cannot be a local representation language tag");

    const auto dup_rep = cx::api::negotiate_language(
        "en", std::vector<std::string_view>{"en-US", "en-us"});
    require(dup_rep.status == cx::api::LanguageNegotiationStatus::invalid_representation,
            "duplicate representation tags must be rejected");

    cx::http::Headers headers;
    require(headers.append("Accept-Language", "fr;q=0.4").has_value(), "append header 1");
    require(headers.append("Accept-Language", "de;q=0.9").has_value(), "append header 2");
    const auto combined = cx::api::negotiate_language(
        headers, std::vector<std::string_view>{"en", "fr", "de"});
    require(combined.ok() && combined.index == 2,
            "multiple Accept-Language headers should combine in order");
}

void test_app_wrapper_sets_content_language_and_vary() {
    cx::api::App app;
    cx::api::RouteSpec route;
    route.method = "GET";
    route.path = "/greeting";
    route.operation_id = "greeting";

    std::string chosen_handler;
    std::vector<cx::api::LanguageRepresentation> reps;
    reps.push_back({
        "en-US",
        cx::api::BodySpec{"text/plain", cx::json::object{{"type", "string"}}, true},
        [&chosen_handler](const cx::api::RequestContext&) {
            chosen_handler = "en-US";
            cx::http::Response res;
            res.status = 200;
            return res;
        },
    });
    reps.push_back({
        "fr-FR",
        cx::api::BodySpec{"text/plain", cx::json::object{{"type", "string"}}, true},
        [&chosen_handler](const cx::api::RequestContext&) {
            chosen_handler = "fr-FR";
            cx::http::Response res;
            res.status = 200;
            require(res.headers.append("Vary", "Accept").has_value(), "seed Vary: Accept");
            return res;
        },
    });

    const auto registered = cx::api::add_language_negotiated(app, route, std::move(reps));
    require(registered.has_value(), "route registration should succeed");
    require(app.routes().size() == 1, "app should contain 1 route");

    cx::http::Request req_fr;
    req_fr.method = "GET";
    req_fr.target = "/greeting";
    require(req_fr.headers.set("Accept-Language", "fr, en;q=0.5").has_value(),
            "set Accept-Language");
    const auto resp_fr = app.dispatch(req_fr);
    require(resp_fr.status == 200 && chosen_handler == "fr-FR",
            "fr handler should run and return 200");
    const auto cl_fr = header_values(resp_fr.headers, "Content-Language");
    require(cl_fr.size() == 1 && cl_fr[0] == "fr-FR",
            "Content-Language should preserve declared representation tag");
    const auto vary_fr = header_values(resp_fr.headers, "Vary");
    require(vary_fr.size() == 2 && vary_fr[0] == "Accept" && vary_fr[1] == "Accept-Language",
            "Vary should retain Accept and append Accept-Language");

    cx::http::Request req_bad;
    req_bad.method = "GET";
    req_bad.target = "/greeting";
    require(req_bad.headers.set("Accept-Language", "en;q=9").has_value(),
            "set invalid Accept-Language");
    const auto resp_bad = app.dispatch(req_bad);
    require(resp_bad.status == 400, "malformed Accept-Language should yield 400");
    require(!header_values(resp_bad.headers, "Vary").empty(),
            "400 response should include Vary: Accept-Language");

    cx::http::Request req_unacceptable;
    req_unacceptable.method = "GET";
    req_unacceptable.target = "/greeting";
    require(req_unacceptable.headers.set("Accept-Language", "ja").has_value(),
            "set unacceptable Accept-Language");
    const auto resp_unacceptable = app.dispatch(req_unacceptable);
    require(resp_unacceptable.status == 406, "unmatched Accept-Language should yield 406");
    require(!header_values(resp_unacceptable.headers, "Vary").empty(),
            "406 response should include Vary: Accept-Language");
}

} // namespace

int main() {
    test_exact_and_case_insensitive_match();
    test_qvalues_and_ties();
    test_wildcard_and_basic_fallback();
    test_empty_and_unacceptable_and_malformed();
    test_invalid_representations_and_headers();
    test_app_wrapper_sets_content_language_and_vary();
    std::cout << "All language negotiation tests passed.\n";
    return 0;
}
