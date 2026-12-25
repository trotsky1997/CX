// SPDX-License-Identifier: Apache-2.0
#include "diagnostic.hpp"
#include "output.hpp"
#include <cassert>
#include <fstream>
#include <iterator>

using namespace cx;

void check_report(const string& raw, int line, int column, const string& message) {
    auto rows = diagnostic_rows("compiler", raw);
    assert(rows.size() == 1);
    const auto& row = rows[0];
    assert(row["message"] == message && row["severity"] == "error");
    assert(row["line"] == line && row["column"] == column);
    assert(row["columnUnit"] == "backend" && row["code"] == "compiler");
    assert(!row.contains("fact") && !row.contains("actions"));
    assert(user_diagnostic("compiler", rows));
    const auto visible = render_diagnostics(rows, false);
    assert(visible.find(message) != string::npos);
    assert(visible.find(":" + std::to_string(line) + ":" + std::to_string(column)) != string::npos);
    auto event = failure("check", "compiler", diagnostic_summary(rows));
    event["diagnosticSchema"] = "cx.diagnostics.v1";
    event["diagnostics"] = rows;
    auto decoded = Json::parse(json_text(event));
    assert(decoded["exitCode"] == 1 && decoded["ok"] == false);
    assert(decoded["diagnostics"][0]["message"] == message);
}

int main(int argc, char** argv) {
    const string no_viable = "no viable prospective destructor";
    const string ambiguous = "ambiguous prospective destructors";
    const string sample = "ERROR: src with spaces/no_viable.cpp:1:18: " + no_viable + "\n";
    const auto normalized = diagnostic_rows("compiler", sample);
    assert(normalized[0]["source"] == "src with spaces/no_viable.cpp");
    check_report(sample, 1, 18, no_viable);
    check_report("ERROR: C:/workspace/ambiguous.cpp:3:19: " + ambiguous, 3, 19, ambiguous);
    for (const string raw : {
             "ERROR: source.cpp:0:4: invalid\n",
             "ERROR: source.cpp:1:99999999999999999999: invalid\n",
             "ERROR: source.cpp:1:x: invalid\n",
             "ERROR: not a located compiler report\n"})
        assert(diagnostic_rows("compiler", raw).empty());
    if (argc == 3) {
        for (int i = 1; i < argc; ++i) {
            std::ifstream in(argv[i]);
            assert(in);
            string actual((std::istreambuf_iterator<char>(in)), {});
            check_report(actual, i == 1 ? 1 : 3, i == 1 ? 18 : 19,
                         i == 1 ? no_viable : ambiguous);
        }
    } else assert(argc == 1);
}
