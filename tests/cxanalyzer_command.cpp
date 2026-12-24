// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/command.hpp>
#include <cassert>
#include <sstream>
using namespace cx::analyzer;
int main() {
    const auto parsed = parse_arguments({"cxanalyzer", "query", "--from", "-", "--json"});
    assert(parsed.operation == "query" && parsed.input == Path("-"));
    Json request{{"format", "cx-analyzer-request/1"}, {"snapshot", 3},
        {"documents", Json::array({{{"source", "main.cpp"}, {"version", 2}, {"text", "int value;\n"}}})},
        {"reports", Json::array({{{"material", "synthetic-unit-facts"}, {"report", {{"format", "cxc.editor-facts.v1"}, {"unit", "fixture"}, {"columnUnit", "byte"},
            {"types", Json::array({{{"id", 1}, {"spelling", "int"}, {"kind", "integer"}}})},
            {"observations", Json::array({{{"file", "main.cpp"}, {"line", 1}, {"column", 5}, {"computed", 1}}})}}}}})},
        {"query", {{"source", "main.cpp"}, {"offset", 4}, {"snapshot", 3}}}};
    std::istringstream input(request.dump()); std::ostringstream output, errors;
    assert(run_command(parsed, input, output, errors) == 0 && errors.str().empty());
    const auto result = Json::parse(output.str());
    assert(result.at("status") == "available" && result.at("observations")[0]["computed"]["spelling"] == "int");
    Command capabilities; capabilities.operation = "capabilities";
    std::istringstream none; std::ostringstream available, no_errors;
    assert(run_command(capabilities, none, available, no_errors) == 0);
    assert(Json::parse(available.str()).at("fullCppChecker") == false);
    Command bad; bad.operation = "query";
    std::ostringstream invalid, diagnostics;
    assert(run_command(bad, none, invalid, diagnostics) == 2 && Json::parse(invalid.str()).at("code") == "input_query");
}
