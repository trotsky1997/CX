// SPDX-License-Identifier: Apache-2.0
#include "diagnostic.hpp"
#include "output.hpp"
#include <cassert>

using namespace cx;

int main() {
    // Primary diagnostic actually emitted by the packaged C++29 compiler
    // for editor_facts.cpp before explicit optional construction.
    const string raw =
        "src/editor_facts.cpp:1654:48: error: conversion from 'const nlohmann::json_abi_v3_12_0::basic_json<>::value_type' {aka 'const nlohmann::json_abi_v3_12_0::basic_json<>'} to 'std::optional<nlohmann::json_abi_v3_12_0::basic_json<> >' is ambiguous\n";
    auto records = diagnostic_rows("compiler", raw);
    assert(records.size() == 1);
    const auto& row = records.front();
    assert(row["code"] == "CX4016" && row["severity"] == "error");
    assert(row["classification"] == "backend-pattern" && !row.contains("fact"));
    assert(row["source"] == "src/editor_facts.cpp" && row["line"] == 1654 && row["column"] == 48);
    assert(row["message"].get<string>().find("is ambiguous") != string::npos);
    assert(!row.contains("actions") && row["suggestions"].size() == 1);
    assert(user_diagnostic("compiler", records));
    assert(diagnostic_summary(records) == "CX4016 The implicit conversion is ambiguous");
    const auto human = render_diagnostics(records, false);
    assert(human.find("implicit conversion is ambiguous") != string::npos);
    assert(human.find("editor_facts.cpp:1654:48") != string::npos);
    assert(human.find("explicitly construct") != string::npos);

    // The same error envelope API used by the command failure handler.
    auto event = failure("build", "compiler", diagnostic_summary(records));
    event["diagnosticSchema"] = "cx.diagnostics.v1";
    event["diagnostics"] = records;
    auto decoded = Json::parse(json_text(event));
    assert(decoded["ok"] == false && decoded["exitCode"] == 1 &&
           decoded["status"] == "failed");
    assert(decoded["diagnostics"][0]["code"] == "CX4016");

    auto ordinary = diagnostic_rows("compiler", "other.cpp:1:2: error: cannot convert 'int' to 'float*'\n");
    assert(ordinary[0]["code"] == "CX4004");
    auto directive = diagnostic_rows("compiler",
        "other.cpp:1:2: error: #error conversion from 'A' to 'B' is ambiguous\n");
    assert(directive[0]["code"] == "compiler");
    auto warning = diagnostic_rows("compiler",
        "other.cpp:1:2: warning: conversion from 'A' to 'B' is ambiguous\n");
    assert(warning[0]["code"] != "CX4016" && !user_diagnostic("compiler", warning));
}
