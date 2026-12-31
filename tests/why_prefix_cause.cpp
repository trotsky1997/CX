// SPDX-License-Identifier: Apache-2.0
#include "service.hpp"
#include <iostream>
#include <cassert>
#include <sstream>

int main() {
    using namespace cx;
    Temp temporary;
    auto unit = [](const char* label, const char* prefix, const char* key, bool cached) {
        return Json{{"label", label}, {"group", "app"}, {"package", "app"},
                    {"prefix", prefix}, {"key", key}, {"module", ""},
                    {"imports", Json::array()}, {"microseconds", 0}, {"cached", cached},
                    {"reason", cached ? "verified dependency closure" : "dependency changed"}};
    };
    auto prefix = [](const char* id, const char* key) {
        return Json{{"id", id}, {"key", key}, {"microseconds", 0}};
    };
    // Test-owned recorded report pair, not measurements or a built baseline.
    // All action/closure keys are opaque fixture values; no digest verification.
    Json before = {{"compiler", Json::object()}, {"plan", {{"target", "linux"}}},
        {"units", Json::array({unit("changed.cpp", "A", "old", false),
                               unit("unchanged.cpp", "B", "same", false),
                               unit("unknown.cpp", "C", "old-unknown", false),
                               unit("ambiguous.cpp", "D", "old-ambiguous", false)})},
        {"precompiledHeaders", Json::array({prefix("A", "a1"), prefix("B", "b1"),
                                              prefix("D", "d1"), prefix("D", "d2")})}};
    Json now = {{"compiler", Json::object()}, {"plan", {{"target", "linux"}}},
        {"units", Json::array({unit("changed.cpp", "A", "new", false),
                               unit("unchanged.cpp", "B", "same", true),
                               unit("unknown.cpp", "C", "new-unknown", false),
                               unit("ambiguous.cpp", "D", "new-ambiguous", false)})},
        {"precompiledHeaders", Json::array({prefix("A", "a2"), prefix("B", "b1"),
                                              prefix("C", "c2"), prefix("D", "d3")})}};
    save_snapshot(temporary.dir, "build", before);
    save_snapshot(temporary.dir, "build", now);
    Options options;
    options.arg = "rebuild";
    options.json = true;
    std::ostringstream output;
    auto* previous = std::cout.rdbuf(output.rdbuf());
    try { explain_build(temporary.dir, options); }
    catch (...) { std::cout.rdbuf(previous); throw; }
    std::cout.rdbuf(previous);
    const auto result = Json::parse(output.str());
    const auto& causes = result.at("causes");
    const auto& changed = causes.at("app/changed.cpp");
    assert(changed.at("changed") == Json::array({"precompiled-header"}));
    assert(changed.at("upstreamPrefix") == "prefix/A" && changed.at("keyChanged") == true);
    const auto& unchanged = causes.at("app/unchanged.cpp");
    assert(unchanged.at("changed") == Json::array({"unchanged"}) && !unchanged.contains("upstreamPrefix"));
    for (const auto* name : {"app/unknown.cpp", "app/ambiguous.cpp"}) {
        const auto& unknown = causes.at(name);
        assert(unknown.at("changed") == Json::array({"preprocessing-or-environment"}));
        assert(!unknown.contains("upstreamPrefix"));
    }
}
