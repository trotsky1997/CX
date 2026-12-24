// SPDX-License-Identifier: Apache-2.0
#include "catalog_collection_resume_bundle.hpp"

#include <cassert>
#include <stdexcept>

using namespace cx::upstream_native;

// Source-only test entry for the parent test runner.
void test_catalog_collection_resume_bundle() {
    const CatalogBundleIdentity a{"a", "scoop", "local", "snapshot-a", "packages"};
    const CatalogBundleIdentity b{"b", "git", "local", "snapshot-b", "repositories"};
    const auto request = [](const CatalogBundleIdentity& id) {
        return Json{{"requests", Json::array({{{"provider", id.provider}, {"registry", id.registry},
            {"snapshot", id.snapshot}, {"scope", id.scope}, {"source", "local-input"}}})}};
    };
    bool fail_once = true;
    std::size_t calls = 0;
    CatalogCollectionResumeBundle bundle([&](const Json& input) -> Json {
        ++calls;
        const auto provider = input.at("requests").at(0).at("provider").get<string>();
        if (provider == "git" && fail_once) {
            fail_once = false;
            throw std::runtime_error("local source unavailable");
        }
        return Json{{"ok", true}, {"records", Json::array({{{"name", provider}}})},
                    {"coverage", {{"complete", true}}}, {"issues", Json::array()}};
    });
    bundle.bind(a);
    bundle.bind(b);
    bundle.collect({a, "", string("second"), request(a)});
    assert(bundle.state("a").status == CatalogBundleStatus::partial);
    assert(bundle.state("a").count == 1 && bundle.state("a").next == "second");
    assert(bundle.cursor().state("a").page == 1);
    bundle.collect({b, "", std::nullopt, request(b)});
    assert(bundle.state("b").status == CatalogBundleStatus::unavailable);
    assert(bundle.state("b").count == 0 && bundle.cursor().state("b").failed);
    bundle.bind(a);
    bundle.collect({a, "second", std::nullopt, request(a)});
    assert(bundle.state("a").status == CatalogBundleStatus::complete);
    assert(bundle.state("a").count == 2 && bundle.state("a").pages.size() == 2);
    assert(bundle.cursor().state("a").complete);
    bundle.collect({b, "", std::nullopt, request(b)});
    assert(bundle.state("b").status == CatalogBundleStatus::complete);
    assert(bundle.state("b").count == 1 && !bundle.cursor().state("b").failed);

    const auto rejects = [](const auto& operation) {
        bool threw = false;
        try { operation(); } catch (const std::invalid_argument&) { threw = true; }
        assert(threw);
    };
    const auto previous_calls = calls;
    rejects([&] { bundle.collect({a, "second", std::nullopt, request(a)}); });
    auto changed = a;
    changed.snapshot = "different";
    rejects([&] { bundle.bind(changed); });
    rejects([&] { bundle.collect({changed, "", std::nullopt, request(changed)}); });
    assert(calls == previous_calls);
    assert(bundle.state("a").count == 2);

    const CatalogBundleIdentity c{"c", "scoop", "local", "snapshot-c", "packages"};
    bundle.bind(c);
    bundle.collect({c, "", string("next"), request(c)});
    rejects([&] { bundle.collect({c, "next", string("next"), request(c)}); });
    rejects([&] { bundle.collect({c, "next", std::nullopt, request(a)}); });
    assert(bundle.state("c").count == 1 && bundle.state("c").next == "next");

    CatalogCollectionResumeBundle incomplete([](const Json&) {
        return Json{{"ok", false}, {"records", Json::array({{{"name", "retained"}}})},
                    {"coverage", {{"complete", false}}}};
    });
    incomplete.bind(a);
    incomplete.collect({a, "", std::nullopt, request(a)});
    assert(incomplete.state("a").status == CatalogBundleStatus::unavailable);
    assert(incomplete.state("a").attempt.at("records").size() == 1);
    assert(incomplete.state("a").count == 0 && incomplete.state("a").next == "");
}
