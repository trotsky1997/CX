// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/analyzer/ownership_query.hpp"

#include <cassert>

using cx::analyzer::Json;
using cx::analyzer::ownership_query;

int main() {
    const Json first{{"materialId", "m1"}, {"reportId", "r1"}, {"snapshot", 7}, {"version", 3},
        {"source", "file:///a.cpp"}, {"offset", 12},
        {"ownershipContext", {{"kind", "borrowed"}, {"lifetime", "native-lifetime-a"}}},
        {"provenance", {{"materialId", "m1"}, {"reportId", "r1"}}}};
    const Json second{{"materialId", "m2"}, {"reportId", "r2"}, {"snapshot", 7}, {"version", 3},
        {"source", "file:///a.cpp"}, {"offset", 12},
        {"ownershipContext", {{"kind", "owning"}, {"lifetime", "native-lifetime-b"}}},
        {"provenance", {{"materialId", "m2"}, {"reportId", "r2"}}}};
    const Json analysis{{"format", "cx-analyzer-report/1"}, {"snapshot", 7},
        {"observations", Json::array({first, second})},
        {"pathReasons", Json::array({Json{{"kind", "lifetime-violation"}, {"materialId", "m1"},
            {"reportId", "r1"}, {"source", "file:///a.cpp"}, {"offset", 12},
            {"coverage", {{"complete", false}, {"native", "reported"}}}})})}};

    const auto both = ownership_query(analysis, Json{{"source", "file:///a.cpp"}, {"offset", 12}, {"snapshot", 7}});
    assert(both.at("status") == "reported");
    assert(both.at("ownership").size() == 2);
    assert(both.at("ownership").at(0).at("lifetime") == "native-lifetime-a");
    assert(both.at("ownership").at(1).at("lifetime") == "native-lifetime-b");

    const auto one = ownership_query(analysis, Json{{"source", "file:///a.cpp"}, {"offset", 12},
        {"snapshot", 7}, {"materialId", "m2"}, {"reportId", "r2"}, {"version", 3}});
    assert(one.at("ownership").size() == 1);
    assert(one.at("ownership").at(0).at("kind") == "owning");

    const auto stale = ownership_query(analysis, Json{{"source", "file:///a.cpp"}, {"offset", 12}, {"snapshot", 6}});
    assert(stale.at("status") == "stale");
    assert(stale.at("ownership").empty());

    const auto provenance = ownership_query(analysis, Json{{"source", "file:///a.cpp"}, {"offset", 12},
        {"snapshot", 7}, {"materialId", "missing"}});
    assert(provenance.at("status") == "unknown");
    assert(provenance.at("ownership").empty());

    const auto unknown = ownership_query(analysis, Json{{"source", "file:///a.cpp"}, {"offset", 13}, {"snapshot", 7}});
    assert(unknown.at("status") == "unknown");
    assert(unknown.at("ownershipInferred") == false);
    return 0;
}
