// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/context.hpp>
#include <cx/test.hpp>
#include <cx/test/runner_main.hpp>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>

namespace {
using namespace cx::analyzer;

void expect(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void expect_json(const Json& actual, const Json& wanted, const char* message) {
    if (!cx::value_matches(actual, wanted, 0.0)) {
        throw std::runtime_error(std::string(message) + ": expected " + wanted.dump() + ", got " + actual.dump());
    }
}

const std::string cpp = "int value = 1;\ntemplate<class T> T id(T);\n";
const std::string cpp2 = "value: int = 1;\n";

Snapshot snapshot() {
    return {42, std::filesystem::path("analyzer-fixtures"),
            {{"main.cpp", cpp, 7, "cpp"}, {"main.cpp2", cpp2, 11, "cpp2"}}};
}

Json typed_report() {
    return {
        {"format", "cxc.editor-facts.v1"}, {"unit", "cpp-unit"}, {"columnUnit", "byte"},
        {"types", Json::array({
            {{"id", 1}, {"spelling", "int"}, {"kind", "integer"}},
            {{"id", 2}, {"spelling", "long"}, {"kind", "integer"}}
        })},
        {"observations", Json::array({
            {{"file", "main.cpp"}, {"line", 1}, {"column", 5},
             {"computed", 1}, {"declared", 1}, {"expected", 2},
             {"expectedContext", "initializer"}, {"extent", "byte-range"},
             {"range", {{"file", "main.cpp"}, {"beginByte", 4}, {"endByte", 9}}},
             {"callContext", {{"arityKnown", true}, {"variadic", false}, {"returnType", 1},
                              {"parameters", Json::array({{{"position", 0}, {"name", "value"}, {"type", 1}}})}}}},
            {{"file", "main.cpp"}, {"line", 2}, {"column", 1},
             {"computed", nullptr}, {"declared", nullptr}, {"expected", nullptr},
             {"constraintContext", {{"templateHeadKnown", true},
                                    {"parameters", Json::array({{{"position", 0}, {"kind", "type"}}})}}}}
        })}
    };
}

Json cpp2_report() {
    return {
        {"format", "cxc.editor-facts.v1"}, {"unit", "cpp2-unit"}, {"columnUnit", "byte"},
        {"types", Json::array({{{"id", 1}, {"spelling", "int"}, {"kind", "integer"}}})},
        {"observations", Json::array({
            {{"file", "main.cpp2"}, {"line", 1}, {"column", 1},
             {"computed", 1}, {"declared", 1}, {"expected", 1}, {"expectedContext", "initializer"}}
        })}
    };
}

void ownership_and_types() {
    auto input = snapshot();
    Context context(input);
    auto report = typed_report();
    context.import_report(report, "cpp-first");
    input.documents[0].text.clear();
    report["types"][0]["spelling"] = "float";
    const auto result = context.query({{"source", "main.cpp"}, {"offset", 4}, {"snapshot", 42}, {"version", 7}});
    expect_json(result.at("status"), "available", "current query status");
    const auto& observation = result.at("observations").at(0);
    expect_json(observation.at("computed").at("spelling"), "int", "owned type spelling");
    expect_json(observation.at("expected").at("spelling"), "long", "expected type reference");
    expect_json(observation.at("expected").at("expectedContext"), "initializer", "expected context");
    const auto inside = context.query({{"source", "main.cpp"}, {"offset", 7}});
    expect_json(inside.at("observations").at(0).at("length"), 5, "byte range");
    const auto call = context.query({{"kind", "call"}, {"source", "main.cpp"}, {"offset", 4}});
    const auto& call_context = call.at("observations").at(0).at("callContext");
    expect_json(call_context.at("returnType").at("spelling"), "int", "return type reference");
    expect_json(call_context.at("parameters").at(0).at("type").at("spelling"), "int", "parameter type reference");
    expect(context.analyze().at("diagnostics").empty(), "different type spellings alone must not produce diagnostics");
}

void stale_queries() {
    Context context(snapshot());
    context.import_report(typed_report(), "cpp");
    const auto stale_snapshot = context.query({{"source", "main.cpp"}, {"offset", 4}, {"snapshot", 41}});
    const auto stale_version = context.query({{"source", "main.cpp"}, {"offset", 4}, {"version", 6}});
    expect_json(stale_snapshot.at("status"), "stale", "old snapshot");
    expect_json(stale_version.at("status"), "stale", "old document version");
    const auto current = context.query({{"source", "main.cpp"}, {"offset", 4}, {"snapshot", 42}, {"version", 7}});
    expect_json(current.at("status"), "available", "current document version");
    const auto constraint = context.query({{"kind", "constraint"}, {"source", "main.cpp"}, {"offset", cpp.find("template")}});
    const auto& observation = constraint.at("observations").at(0);
    expect(observation.at("computed").is_null(), "unknown computed type must remain null");
    expect_json(observation.at("constraintContext").at("satisfiability"), "unavailable", "unknown constraint result");
}

void separate_materials_and_languages() {
    Context context(snapshot());
    auto first = typed_report();
    auto second = typed_report();
    second["types"][0]["spelling"] = "short";
    context.import_report(first, "cpp-first");
    context.import_report(second, "cpp-second");
    context.import_report(cpp2_report(), "cpp2");
    const auto both = context.query({{"source", "main.cpp"}, {"offset", 4}});
    expect_json(both.at("status"), "multiple-observations", "multiple materials");
    const auto& observations = both.at("observations");
    expect(observations.size() == 2, "two CPP observations");
    expect_json(observations.at(0).at("computed").at("spelling"), "int", "first type graph");
    expect_json(observations.at(1).at("computed").at("spelling"), "short", "second type graph");
    expect(observations.at(0).at("computed").at("materialId") != observations.at(1).at("computed").at("materialId"),
           "type IDs must be scoped to their material");
    const auto selected = context.query({{"source", "main.cpp"}, {"offset", 4}, {"materialId", "material-1"}});
    expect_json(selected.at("observations").at(0).at("computed").at("spelling"), "int", "material selection");
    const auto cpp2_result = context.query({{"source", "main.cpp2"}, {"offset", 0}, {"version", 11}});
    expect_json(cpp2_result.at("status"), "available", "CPP2 query");
    expect_json(cpp2_result.at("observations").at(0).at("computed").at("spelling"), "int", "CPP2 type graph");
    expect_json(context.query({{"source", "main.cpp2"}, {"offset", 0}, {"version", 10}}).at("status"),
                "stale", "CPP2 old version");
}

void reported_diagnostics() {
    Context context(snapshot());
    const Json location{{"file", "main.cpp"}, {"line", 1}, {"column", 5}, {"columnUnit", "byte"}};
    const Json records = Json::array({
        {{"schema", "cxc.diagnostic-facts.v1"}, {"kind", "diagnostic"}, {"severity", "error"},
         {"location", location}, {"facts", Json::array({
             {{"kind", "conversion"}, {"actualType", "const char*"}, {"expectedType", "int"}}
         })}},
        {{"schema", "cxc.overload.v1"}, {"kind", "resolution"}, {"outcome", "ambiguous"},
         {"location", location}, {"candidates", Json::array({
             {{"signature", "void f(int)"}, {"selected", false}, {"viability", "viable"}}
         })}}
    });
    context.import_report(records, "compiler-records");
    const auto result = context.analyze();
    expect_json(result.at("status"), "reported-errors", "reported errors");
    expect(result.at("diagnostics").size() == 2, "diagnostic and overload records");
    expect_json(result.at("diagnostics").at(0).at("provider"), "CxAanalyzer", "diagnostic provider");
    expect_json(result.at("fullCppChecker"), false, "analysis scope");
}

void invalid_utf8_point() {
    Context context({1, "analyzer-fixtures", {{"utf.cpp", "// \xf0\x9f\x98\x80\n", 0, "cpp"}}});
    auto report = typed_report();
    report["observations"] = Json::array({{{"file", "utf.cpp"}, {"line", 1}, {"column", 5}, {"computed", 1}}});
    context.import_report(report, "invalid-point");
    const auto result = context.analyze();
    expect(result.at("observations").empty(), "a point inside a UTF-8 scalar must be rejected");
    expect(!result.at("limitations").empty(), "rejected point must be reported");
}
}

CX_TEST("native-analyzer", "ownership and types") { ownership_and_types(); }
CX_TEST("native-analyzer", "stale queries") { stale_queries(); }
CX_TEST("native-analyzer", "separate materials and languages") { separate_materials_and_languages(); }
CX_TEST("native-analyzer", "reported diagnostics") { reported_diagnostics(); }
CX_TEST("native-analyzer", "invalid UTF-8 point") { invalid_utf8_point(); }
int main(int argc, char** argv) { return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr); }
