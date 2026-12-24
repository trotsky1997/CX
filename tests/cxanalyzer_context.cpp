// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/context.hpp>
#include <cassert>
using namespace cx::analyzer;
int main() {
    const auto directory = std::filesystem::absolute("analyzer-semantic-fixture");
    const std::string source = "int value = 1;\ntemplate<class T> T id(T);\n";
    Snapshot snapshot{5, directory, {{"main.cpp", source, 3, "cpp"}}};
    Context context(snapshot);
    Json report{{"format", "cxc.editor-facts.v1"}, {"unit", "unit-a"}, {"columnUnit", "byte"},
        {"types", Json::array({{{"id", 1}, {"spelling", "int"}, {"kind", "integer"}}, {{"id", 2}, {"spelling", "long"}, {"kind", "integer"}}})},
        {"observations", Json::array({{{"file", "main.cpp"}, {"line", 1}, {"column", 5}, {"computed", 1}, {"declared", 1}, {"expected", 2}, {"expectedContext", "initializer"}, {"extent","byte-range"}, {"range",{{"file","main.cpp"},{"beginByte",4},{"endByte",9}}},
            {"callContext", {{"arityKnown", true}, {"variadic", false}, {"returnType", 1}, {"parameters", Json::array({{{"position", 0}, {"name", "value"}, {"type", 1}}})}}},
            {{"file", "main.cpp"}, {"line", 2}, {"column", 1}, {"computed", nullptr}, {"declared", nullptr}, {"expected", nullptr},
             {"constraintContext", {{"templateHeadKnown", true}, {"parameters", Json::array({{{"position", 0}, {"kind", "type"}}})}}}})}};
    context.import_report(report, "first-report");
    snapshot.documents[0].text = "changed external text";
    report["types"][0]["spelling"] = "float";
    const auto first = context.query({{"source", "main.cpp"}, {"offset", 4}, {"snapshot", 5}, {"version", 3}});
    assert(first.at("status") == "available" && first.at("observations")[0]["computed"]["spelling"] == "int");
    assert(first.at("observations")[0]["expected"]["expectedContext"] == "initializer");
    assert(context.query({{"source","main.cpp"},{"offset",7}}).at("observations")[0]["length"]==5);
    assert(context.analyze().at("diagnostics").empty()); // Different type spellings are not a C++ conversion checker.
    const auto call = context.query({{"kind", "call"}, {"source", "main.cpp"}, {"offset", 4}});
    assert(call.at("observations")[0]["callContext"]["parameters"][0]["type"]["spelling"] == "int");
    const auto declaration = source.find("template");
    const auto constraint = context.query({{"kind", "constraint"}, {"source", "main.cpp"}, {"offset", declaration}});
    assert(constraint.at("observations")[0]["computed"].is_null());
    assert(constraint.at("observations")[0]["constraintContext"]["satisfiability"] == "unavailable");
    context.import_report(report, "second-report-same-ids");
    const auto both = context.query({{"source", "main.cpp"}, {"offset", 4}});
    assert(both.at("status") == "multiple-observations" && both.at("observations").size() == 2);
    assert(both.at("observations")[0]["computed"]["materialId"] != both.at("observations")[1]["computed"]["materialId"]);
    assert(context.query({{"source", "main.cpp"}, {"offset", 4}, {"materialId", "material-1"}}).at("observations")[0]["computed"]["spelling"] == "int");
    assert(context.query({{"source", "main.cpp"}, {"offset", 4}, {"snapshot", 4}}).at("status") == "stale");
    assert(context.query({{"source", "main.cpp"}, {"offset", 4}, {"version", 2}}).at("status") == "stale");
    Json records = Json::array({
        {{"schema", "cxc.diagnostic-facts.v1"}, {"kind", "diagnostic"}, {"severity", "error"}, {"location", {{"file", "main.cpp"}, {"line", 1}, {"column", 5}, {"columnUnit", "byte"}}},
            {"facts", Json::array({{{"kind", "conversion"}, {"actualType", "const char*"}, {"expectedType", "int"}}})}},
        {{"schema", "cxc.overload.v1"}, {"kind", "resolution"}, {"outcome", "ambiguous"}, {"location", {{"file", "main.cpp"}, {"line", 1}, {"column", 5}, {"columnUnit", "byte"}}},
            {"candidates", Json::array({{{"signature", "void f(int)"}, {"selected", false}, {"viability", "viable"}}})}}});
    context.import_report(records, "compiler-records");
    const auto analyzed = context.analyze();
    assert(analyzed.at("diagnostics").size() == 2 && analyzed.at("status") == "reported-errors");
    assert(analyzed.at("diagnostics")[0]["provider"] == "CxAanalyzer" && analyzed.at("fullCppChecker") == false);
    Context physical({7, directory, {{"generated.cpp", "int value;", 2, "cpp"}, {"source.cpp2", "value: int;", 4, "cpp2"}}});
    auto material = report;
    material["observations"] = Json::array({{{"file","source.cpp2"},{"line",1},{"column",1},{"computed",1},
        {"extent","byte-range"},{"range",{{"file","generated.cpp"},{"beginByte",4},{"endByte",9}}}}});
    physical.import_report(material, "physical-id");
    assert(physical.query({{"source","generated.cpp"},{"offset",6}}).at("status") == "available");
    assert(physical.query({{"source","source.cpp2"},{"offset",0}}).at("status") == "unknown");
    material["observations"][0]["range"]["file"] = "unowned.cpp";
    physical.import_report(material, "unowned-physical-id");
    assert(physical.query({{"source","source.cpp2"},{"offset",0}}).at("status") == "unknown");
    Context unicode({1, directory, {{"utf.cpp", "// \xf0\x9f\x98\x80\n", 0, "cpp"}}});
    report["observations"] = Json::array({{{"file", "utf.cpp"}, {"line", 1}, {"column", 5}, {"computed", 1}}}); // Middle of the UTF-8 scalar.
    unicode.import_report(report, "invalid-point");
    assert(unicode.analyze().at("observations").empty() && !unicode.analyze().at("limitations").empty());
}
