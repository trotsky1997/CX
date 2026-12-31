// SPDX-License-Identifier: Apache-2.0
// Exercise the same dispatcher used by actual compiler and linker messages.
#include "diagnostic.hpp"
#include <climits>

using namespace cx;

int main() {
    const string first = "ld: a.cpp:0007:(.text+0x4): undefined reference to `f(int)'\r";
    const string last = "C:\\project src\\b.cpp:27:(.text+0x8): multiple definition of 'g'";
    const auto rows = diagnostic_rows("compiler", "linking example\n\n" + first +
        "\nld.lld: undefined symbol: other\r\n\nduplicate symbol: extra\n" + last);
    if (rows.size() != 4 || !user_diagnostic("compiler", rows) ||
        diagnostic_summary(rows) != "CX4010 No linked definition for f(int)")
        return 1;
    for (const auto &row : rows)
        if (row.at("stage") != "link" || row.at("severity") != "error" ||
            row.at("classification") != "backend-pattern" || row.at("provenance") != "linker-text")
            return 2;
    if (rows[0].at("symbol") != "f(int)" || rows[0].at("message").get<string>() != first ||
        rows[0].at("source") != "a.cpp" || rows[0].at("line") != 7 ||
        rows[0].at("primaryRole") != "reference" || rows[0].at("locationPrecision") != "line")
        return 3;
    if (rows[1].at("symbol") != "other" || rows[1].at("code") != "CX4010" ||
        rows[2].at("symbol") != "extra" || rows[2].at("code") != "CX4011" ||
        rows[3].at("source") != "C:\\project src\\b.cpp" || rows[3].at("line") != 27 ||
        rows[3].at("primaryRole") != "definition" || rows[3].at("message").get<string>() != last)
        return 4;

    const string prefix = "linking x\nsource.cpp:";
    const string suffix = ":(.text): undefined reference to `func'\n";
    const auto max_line = diagnostic_rows("compiler", prefix + std::to_string(INT_MAX) + suffix);
    if (max_line.size() != 1 || max_line[0].at("line") != INT_MAX)
        return 5;
    const string malformed[] = {"", "0", "0000", "-1", "+7", " 2", "9 ", "8x", "0x1",
        std::to_string(static_cast<unsigned>(INT_MAX) + 1), string(128, '9'), string("2\0", 2)};
    for (const auto &field : malformed) {
        const auto invalid = diagnostic_rows("compiler", prefix + field + suffix);
        if (invalid.size() != 1 || invalid[0].at("symbol") != "func" ||
            invalid[0].contains("line") || invalid[0].contains("source") ||
            invalid[0].contains("locationPrecision") || invalid[0].contains("primaryRole"))
            return 6;
    }

    const string marker = "undefined symbol: ";
    const string full = marker + string(16384 - marker.size(), 'z');
    const auto limits = diagnostic_rows("compiler",
        "linking x\n" + full + "\n" + full + "X\n" + marker + "after");
    if (limits.size() != 2 || limits[0].at("symbol").get<string>() != string(300, 'z') + "..." ||
        limits[0].at("message").get<string>() != full.substr(0, 1024) + "..." || limits[1].at("symbol") != "after")
        return 7;
    const string bytes("a\0b", 3);
    const auto embedded = diagnostic_rows("compiler", "linking x\n" + marker + bytes + "\n");
    if (embedded.size() != 1 || embedded[0].at("symbol").get<string>() != bytes)
        return 8;
    string many = "linking x\n";
    for (int i = 0; i < 129; ++i)
        many += marker + std::to_string(i) + "\n";
    const auto capped = diagnostic_rows("compiler", many);
    if (capped.size() != 128 || capped.back().at("symbol") != "127")
        return 9;
    if (!diagnostic_rows("compiler", first).empty() ||
        !diagnostic_rows("cppfront", "linking x\n" + first).empty() ||
        !diagnostic_rows("compiler", "linking x\nundefined symbol:  \t\r\n").empty())
        return 10;

    // A link stream without any symbol records still takes the compiler fallback.
    const auto fallback = diagnostic_rows("compiler",
        "linking x\na.cpp:4:1: error: conversion from 'A' to 'B' is ambiguous\n");
    if (fallback.size() != 1 || fallback[0].at("code") != "CX4016" || fallback[0].at("stage") != "compile")
        return 11;
    if (!diagnostic_help(string("CX4010\0x", 8)).is_null())
        return 12;
    const auto tagged = diagnostic_rows("compiler", "", Json::array({
        {{"code", "CX9999"}, {"message", "[CX9999] label"}},
        {{"message", string("before\0", 7) + "no member named 'item'"}},
        {{"severity", "note"}, {"message", "type does not satisfy constraint"}}
    }));
    if (tagged.size() != 2 || tagged[0].at("title") != "label" ||
        tagged[1].at("code") != "CX4014" ||
        tagged[1].at("related")[0].at("role") != "failedRequirement")
        return 13;
    return 0;
}
