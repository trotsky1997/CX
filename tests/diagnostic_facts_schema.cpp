// SPDX-License-Identifier: Apache-2.0
#include "diagnostic.hpp"
#include <cassert>
#include <fstream>

int main(int argc, char** argv) {
    using namespace cx;
    assert(argc == 2);
    const Path cwd = fs::absolute(path(argv[1])).lexically_normal();
    const Path input = cwd / "module.cpp";
    const Path stream = cwd / "facts.jsonl";
    auto row = Json{{"source", u8(input)}, {"line", 42}, {"severity", "error"},
                    {"column", 3}, {"columnUnit", "display"}, {"message", "original compiler error"}};
    auto valid = Json{{"schema", "cxc.diagnostic-facts.v1"}, {"kind", "diagnostic"},
                      {"ordinal", 1}, {"severity", "fatal"},
                      {"location", {{"file", "module.cpp"}, {"line", 42}, {"column", 7}, {"columnUnit", "byte"}}},
                      {"facts", Json::array({{{"kind", "conversion"}, {"actualType", "int"}, {"expectedType", "Widget"}}})}};
    auto run = [&](const Json& sidecar, Json rows) {
        std::ofstream output(stream, std::ios::binary | std::ios::trunc);
        for (auto& record : sidecar) output << record.dump() << '\n';
        output.close();
        assert(output);
        join_diagnostic_facts(stream, cwd, input, rows);
        return rows;
    };
    const Json rows = Json::array({row});
    auto projected = run(Json::array({valid}), rows);
    assert(projected[0].at("frontendOrdinal") == 1);
    assert(projected[0].at("column") == 3 && projected[0].at("columnUnit") == "display");
    assert(projected[0].at("frontendLocation").at("source") == u8(input) &&
           projected[0].at("frontendLocation").at("column") == 7 &&
           projected[0].at("frontendLocation").at("columnUnit") == "byte");
    assert(projected[0].at("fact").at("actualType") == "int");
    assert(projected[0].at("message") == row.at("message"));
    auto decimal = valid;
    decimal["ordinal"] = 1.0;
    assert(run(Json::array({decimal}), rows) == rows);
    decimal["ordinal"] = 2.0;
    assert(run(Json::array({valid, decimal}), rows) == rows);
    auto wrong_unit = valid;
    wrong_unit["location"]["columnUnit"] = "display";
    assert(run(Json::array({wrong_unit}), rows) == rows);
    auto wrong_line = valid;
    wrong_line["location"]["line"] = 42.0;
    assert(run(Json::array({wrong_line}), rows) == rows);
    auto second = valid;
    second["ordinal"] = 2;
    assert(run(Json::array({valid, second}), rows) == rows);
    auto bad_row = row;
    bad_row["line"] = 42.5;
    const Json mixed = Json::array({bad_row, row});
    auto sane = run(Json::array({valid}), mixed);
    assert(sane[0] == bad_row && sane[1].contains("frontendOrdinal"));
}
