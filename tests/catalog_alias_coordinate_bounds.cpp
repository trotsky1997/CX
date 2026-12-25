// SPDX-License-Identifier: Apache-2.0
#include "catalog_aliases.hpp"
#include <cassert>
#include <stdexcept>
using namespace cx::upstream_native;
using cx::Json;
using cx::string;

int main() {
    const Json base = {{"provider", "conda"}, {"registry", "local"}, {"package", "libfoo"}};
    auto version = base; version["version"] = "1";
    auto variant = version; variant["platform"] = "linux-x64";
    auto alias = [&](const char *name, Json coordinates) {
        return Json{{"name", name}, {"scope", "local"}, {"provenance", "fixture declaration"},
                    {"coordinates", std::move(coordinates)}};
    };
    auto document = [&](Json aliases) {
        return Json{{"format", "cx-catalog-aliases/1"}, {"aliases", std::move(aliases)}}.dump();
    };
    Bounds bound;
    bound.max_records = 3;
    auto input = document(Json::array({alias("foo", Json::array({base, version, variant}))}));
    auto parsed = parse_catalog_aliases(input, bound);
    assert(parsed.aliases.size() == 1 && parsed.aliases[0].coordinates.size() == 3);
    assert(describe_catalog_aliases(parsed) == Json::parse(input));
    // The same coordinate may independently appear in a different declared alias;
    // no implicit package identity rewriting or cross-alias deduplication.
    input = document(Json::array({alias("foo", Json::array({base})), alias("bar", Json::array({base, variant}))}));
    parsed = parse_catalog_aliases(input, bound);
    assert(parsed.aliases.size() == 2 && parsed.aliases[1].coordinates.size() == 2);
    assert(describe_catalog_aliases(parsed) == Json::parse(input));

    auto reject_count = [&](const string &raw, Bounds limits, const char *message) {
        bool rejected = false;
        try { (void)parse_catalog_aliases(raw, limits); }
        catch (const std::length_error &e) { assert(string(e.what()) == message); rejected = true; }
        assert(rejected);
    };
    bound.max_records = 2;
    reject_count(document(Json::array({alias("foo", Json::array({base, version, variant}))})), bound,
                 "alias coordinate count exceeds bound");
    reject_count(input, bound, "alias coordinate count exceeds bound");
    reject_count(document(Json::array({alias("a", Json::array({base})), alias("b", Json::array({base})),
                                       alias("c", Json::array({base}))})), bound, "alias count exceeds bound");

    auto duplicate = document(Json::array({alias("foo", Json::array({version, version}))}));
    bool rejected = false;
    try { (void)parse_catalog_aliases(duplicate, bound); }
    catch (const std::invalid_argument &e) {
        assert(string(e.what()) == "duplicate alias coordinate: foo");
        rejected = true;
    }
    assert(rejected);
}
