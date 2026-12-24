// SPDX-License-Identifier: Apache-2.0
#include "msvc_dependency_report_merge.hpp"

#include <cassert>

using namespace cx;

namespace {
using namespace cx::msvc;

Json record(const char* source) {
    return Json{{"source", source}, {"primaryOutput", nullptr},
                {"provides", Json::array()}, {"requires", Json::array()},
                {"includes", Json::array()}, {"headerUnits", Json::array()},
                {"extra", Json::object()}};
}

Json document(const Json& records) {
    return Json{{"format", "cx-msvc-dependency-report/1"}, {"schema", "p1689"},
                {"records", records}, {"extra", Json::object()}};
}

DependencyReportUnit unit(const char* target, const char* config, const char* role,
                          const Json& doc) {
    return {target, config, role, path("C:/build"), doc, Path{}};
}

void merge_configurations_and_roles() {
    auto first = record("C:/src/./main.cpp");
    first["primaryOutput"] = "C:/build/main.obj";
    first["includes"] = Json::array({"C:/src/a.hpp"});
    first["provides"] = Json::array({Json{{"name", "math:detail"},
        {"interface", true}, {"bmi", "C:/build/math.ifc"}, {"source", "C:/src/main.cpp"}}});
    first["requires"] = Json::array({Json{{"name", "base"}, {"bmi", nullptr},
        {"source", nullptr}, {"lookupMethod", nullptr}}});
    first["headerUnits"] = Json::array({Json{{"name", "vector"},
        {"bmi", "C:/build/vector.ifc"}, {"source", nullptr}, {"lookupMethod", "include-angle"}}});
    auto second = record("C:/src/main.cpp");
    second["primaryOutput"] = "C:/other/main.obj";
    second["includes"] = Json::array({"C:/src/a.hpp", "C:/src/b.hpp"});
    const auto merged = merge_dependency_reports({
        unit("app", "Debug", "compile", document(Json::array({first}))),
        unit("lib", "Debug", "compile", document(Json::array({second}))),
        unit("app", "Release", "compile", document(Json::array({first}))),
        unit("app", "Debug", "scan", document(Json::array({first})))});
    const auto& rows = merged.at("records");
    assert(rows.size() == 3);
    assert(rows[0].at("targets").size() == 2);
    assert(rows[0].at("primaryOutputs").size() == 2);
    assert(rows[0].at("includes").size() == 2);
    assert(rows[0].at("provides") == first.at("provides"));
    assert(rows[0].at("requires") == first.at("requires"));
    assert(rows[0].at("headerUnits") == first.at("headerUnits"));
    assert(rows[0].at("observations").size() == 2);
    assert(rows[1].at("configuration") == "Release");
    assert(rows[2].at("role") == "scan");
    assert(merged.at("unresolved").empty());
}

void preserve_unresolved() {
    auto missing = record("unused");
    missing["source"] = nullptr;
    auto malformed = record("C:/src/bad.cpp");
    malformed["includes"] = "invalid";
    const Json unknown{{"format", "future/9"}, {"records", Json::array()}};
    const auto merged = merge_dependency_reports({
        unit("a", "Debug", "compile", unknown),
        unit("a", "Debug", "compile", document(Json::array({missing, missing, malformed})))});
    assert(merged.at("records").empty());
    assert(merged.at("unresolved").size() == 4);
    assert(merged.at("unresolved")[0].at("reason") == "unknown-schema");
    assert(merged.at("unresolved")[1].at("reason") == "missing-source");
    assert(merged.at("unresolved")[3].at("reason") == "invalid-record");
    assert(merged.at("reports")[0].at("document") == unknown);
}

void parse_compiler_reports() {
    const Json msvc_report{{"Version", "1.2"}, {"Data", Json{
        {"Source", "main.cpp"}, {"ProvidedModule", "math"},
        {"Includes", Json::array({"a.hpp"})},
        {"ImportedModules", Json::array({Json{{"Name", "base"}, {"BMI", "base.ifc"}}})},
        {"ImportedHeaderUnits", Json::array({Json{{"Header", "vector"}, {"BMI", "vector.ifc"}}})}}}};
    const Json p1689{{"version", 1}, {"revision", 0}, {"rules", Json::array({
        Json{{"source-path", "other.cpp"}, {"primary-output", "other.obj"},
             {"requires", Json::array({Json{{"logical-name", "math"}},
                 Json{{"logical-name", "a.hpp"}, {"lookup-method", "include-quote"}}})}}})}};
    const auto merged = merge_dependency_reports({unit("app", "Debug", "compile", msvc_report),
        unit("app", "Debug", "compile", p1689)});
    assert(merged.at("unresolved").empty());
    const auto& rows = merged.at("records");
    assert(rows.size() == 2);
    assert(rows[0].at("provides")[0].at("name") == "math");
    assert(rows[0].at("requires")[0].at("name") == "base");
    assert(rows[0].at("headerUnits")[0].at("name") == "vector");
    assert(rows[0].at("includes").size() == 1);
    assert(rows[1].at("requires")[0].at("name") == "math");
    assert(rows[1].at("headerUnits")[0].at("lookupMethod") == "include-quote");
}
} // namespace

int main() {
    merge_configurations_and_roles();
    preserve_unresolved();
    parse_compiler_reports();
    return 0;
}
