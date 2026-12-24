// SPDX-License-Identifier: Apache-2.0
#include "editor_analyzer_workspace_diagnostics.hpp"
#include <cassert>

// Source-only tests. The parent test runner may call this entry point.
void test_editor_analyzer_workspace_diagnostics() {
    using namespace cx::editor;
    const Json bindings = Json::array({
        {{"uri", "file:///a.cpp"}, {"source", "a.cpp"}, {"version", 7}, {"text", "a\xf0\x9f\x98\x80z\n"}}
    });
    const Json location{{"source", "a.cpp"}, {"version", 7}, {"offset", 1}, {"length", 4}};
    const Json analysis{
        {"status", "reported-errors"},
        {"limitations", Json::array({{{"reason", "partial"}}})},
        {"diagnostics", Json::array({
            {{"location", location}, {"message", "first"}, {"analysisContext", "compiler-0"}},
            {{"location", location}, {"message", "second"}, {"analysisContext", "compiler-1"}},
            {{"source", "a.cpp"}, {"version", 6}, {"offset", 0}},
            {{"source", "a.cpp"}, {"version", 7}, {"offset", 2}},
            {{"message", "no location"}}
        })}
    };
    const auto projected = project_analyzer_workspace_diagnostics(analysis, bindings);
    assert(projected.at("groups").size() == 2);
    const auto& range = projected.at("groups").at(0).at("diagnostics").at(0).at("range");
    assert(range.at("start").at("line") == 0);
    assert(range.at("start").at("character") == 1);
    assert(range.at("end").at("character") == 3);
    assert(projected.at("groups").at(1).at("analysisContext") == "compiler-1");
    assert(projected.at("unplaced").size() == 3);
    assert(projected.at("unplaced").at(0).at("reason") == "stale-version");
    assert(projected.at("unplaced").at(1).at("reason") == "unsupported-byte-range");
    assert(projected.at("report").at("limitations") == analysis.at("limitations"));

    Json conflicting = bindings;
    Json other = bindings.at(0);
    other["uri"] = "file:///other.cpp";
    conflicting.push_back(other);
    const auto ambiguous = project_analyzer_workspace_diagnostics(analysis, conflicting);
    assert(ambiguous.at("groups").empty());
    assert(ambiguous.at("unplaced").at(0).at("reason") == "unbound-source");
    const auto absent = project_analyzer_workspace_diagnostics({{"status", "disabled"}}, bindings);
    assert(absent.at("groups").empty());
    assert(absent.at("report").at("status") == "disabled");

    Json owned;
    {
        Json temporary = analysis;
        owned = project_analyzer_workspace_diagnostics(temporary, bindings);
        temporary = nullptr;
    }
    assert(owned.at("groups").at(0).at("diagnostics").at(0).at("diagnostic").at("message") == "first");
}
