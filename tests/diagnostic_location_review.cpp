// SPDX-License-Identifier: Apache-2.0
#include "diagnostic.hpp"
#include <cassert>

using namespace cx;

int main() {
    Json row = {{"source", "sample.cpp"}, {"line", 7},
        {"column", 4}, {"endColumn", 5}, {"columnUnit", "byte"},
        {"excerpt", "\t\xc3\xa9x"}, {"severity", "error"},
        {"message", "type mismatch"}, {"code", "CX4004"},
        {"actions", Json::array({{{"title", "Review the argument"},
                                  {"edits", Json::array({{{"replacement", "other"}}})}}})},
        {"suggestions", Json::array({"Check the receiving type"})}};
    auto unknown = row;
    unknown.erase("columnUnit");
    auto line = row;
    line["locationPrecision"] = "line";
    Json records = Json::array({row, unknown, line});
    describe_locations(records);
    assert(records[0]["byteColumn"] == 4);
    assert(records[0]["displayColumn"] == 10);
    assert(records[0]["endByteColumn"] == 5);
    assert(records[0]["endDisplayColumn"] == 11);
    assert(!records[1].contains("byteColumn") && !records[1].contains("displayColumn"));
    assert(!records[2].contains("byteColumn") && !records[2].contains("displayColumn"));

    const auto before = records;
    const auto rendered = render_diagnostics(Json::array({records[0]}), false);
    assert(rendered.find("sample.cpp:7:10") != string::npos);
    assert(rendered.find("^") != string::npos);
    assert(rendered.find("review") != string::npos);
    assert(rendered.find("Review the argument") != string::npos);
    assert(rendered.find("help") != string::npos);
    assert(rendered.find("Check the receiving type") != string::npos);
    const auto only_line = render_diagnostics(Json::array({records[2]}), false);
    assert(only_line.find("sample.cpp:7\n") != string::npos);
    assert(only_line.find("^") == string::npos);
    assert(records == before && records[0]["actions"] == row["actions"]);
}
