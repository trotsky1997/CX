// SPDX-License-Identifier: Apache-2.0
#include "editor_analyzer_workspace_diagnostics.hpp"
#include <cassert>

// Executable focused workspace diagnostic projection tests.
void test_editor_analyzer_workspace_diagnostics() {
    using namespace cx::editor;
    using cx::Json;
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

    const Json crlf_bindings = Json::array({
        {{"uri", "file:///crlf.cpp"}, {"source", "crlf.cpp"}, {"version", 3}, {"text", "a\r\nb"}},
        {{"uri", "file:///malformed.cpp"}, {"source", "bad.cpp"}, {"version", 3}, {"text", "\xc3"}}
    });
    const Json crlf_analysis{{"status", "reported-errors"}, {"diagnostics", Json::array({
        {{"source", "crlf.cpp"}, {"version", 3}, {"offset", 2}, {"length", 0}},
        {{"source", "crlf.cpp"}, {"version", 3}, {"offset", 0}, {"length", 2}},
        {{"source", "bad.cpp"}, {"version", 3}, {"offset", 0}, {"length", 1}},
        {{"source", "crlf.cpp"}, {"version", 2}, {"offset", 3}, {"length", 1}},
        {{"source", "crlf.cpp"}, {"version", 3}, {"offset", 3}, {"length", 1}}
    })}};
    const auto cleaned = project_analyzer_workspace_diagnostics(crlf_analysis, crlf_bindings);
    assert(cleaned["groups"].size() == 1);
    assert(cleaned["groups"][0]["source"] == "crlf.cpp" && cleaned["groups"][0]["version"] == 3);
    assert(cleaned["groups"][0]["diagnostics"].size() == 1);
    assert(cleaned["groups"][0]["diagnostics"][0]["range"]["start"]["line"] == 1);
    assert(cleaned["unplaced"].size() == 4);
    for (int i = 0; i < 3; ++i) assert(cleaned["unplaced"][i]["reason"] == "unsupported-byte-range");
    assert(cleaned["unplaced"][3]["reason"] == "stale-version");
    assert(cleaned["unplaced"][0]["diagnostic"] == crlf_analysis["diagnostics"][0]);

    const Json diagnostic_schema{{"status", 42}, {"diagnostics", Json::array({
        {{"location", false}, {"source", "a.cpp"}, {"version", 7}, {"offset", 0}},
        {{"source", ""}, {"version", 7}, {"offset", 0}},
        {{"source", "empty-uri.cpp"}, {"version", 7}, {"offset", 0}},
        {{"source", "a.cpp"}, {"version", 7}, {"offset", 1}, {"length", 4}}
    })}};
    Json sparse_bindings = bindings;
    sparse_bindings.push_back({{"source", ""}, {"uri", "file:///empty.cpp"}, {"version", 7}, {"text", "x"}});
    sparse_bindings.push_back({{"source", "empty-uri.cpp"}, {"uri", ""}, {"version", 7}, {"text", "x"}});
    const auto partial = project_analyzer_workspace_diagnostics(diagnostic_schema, sparse_bindings);
    assert(partial.at("status") == "unknown" && partial.at("report").at("status") == 42);
    assert(partial.at("groups").size() == 1 && partial.at("groups").at(0).at("diagnostics").size() == 1);
    assert(partial.at("unplaced").size() == 3);
    assert(partial.at("unplaced").at(0).at("reason") == "unsupported-location");
    assert(partial.at("unplaced").at(1).at("reason") == "unbound-source");
    assert(partial.at("unplaced").at(2).at("reason") == "unbound-source");

    Json owned;
    {
        Json temporary = analysis;
        owned = project_analyzer_workspace_diagnostics(temporary, bindings);
        temporary = nullptr;
    }
    assert(owned.at("groups").at(0).at("diagnostics").at(0).at("diagnostic").at("message") == "first");
}

int main() { test_editor_analyzer_workspace_diagnostics(); }
