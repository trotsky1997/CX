// SPDX-License-Identifier: Apache-2.0
#include "../src/msvc_native_diagnostic_links.hpp"

#include <cassert>

// Called by the project's test entry point.
void test_msvc_native_diagnostic_links() {
    using namespace cx;
    using namespace cx::msvc;

    NativeDiagnosticContext context;
    context.directory = path("build");
    context.unit = path("generated/unit.cpp");
    context.target = "app";
    context.source_links.push_back({path("generated/unit.cpp"), 12, 4,
                                    path("src/unit.cpp2"), 7, 2});
    const string captured =
        "generated/unit.cpp(12,4): error C2065: 'x': undeclared identifier\r\n"
        "include/header.hpp(3): note: declared here\n"
        "generated/unit.cpp(12,5): warning C4100: unreferenced parameter\n"
        "sample.lib(codec.obj) : error LNK2019: unresolved external symbol ?decode@@YAHXZ referenced in function main\n"
        "LINK : fatal error LNK1104: cannot open file 'missing.lib'\n";
    const Json report = native_diagnostic_links(captured, context);
    assert(report.at("format") == "cx-msvc-native-diagnostic-links/1");
    const auto& rows = report.at("records");
    assert(rows.size() == 4);
    const auto& error = rows.at(0);
    assert(error.at("code") == "C2065");
    assert(error.at("raw") == "generated/unit.cpp(12,4): error C2065: 'x': undeclared identifier");
    assert(error.at("message") == "'x': undeclared identifier");
    assert(error.at("source") == u8(path("build/generated/unit.cpp").lexically_normal()));
    assert(error.at("line") == 12 && error.at("column") == 4);
    assert(error.at("target") == "app");
    assert(error.at("unit") == u8(path("build/generated/unit.cpp").lexically_normal()));
    assert(error.at("original").at("source") == u8(path("build/src/unit.cpp2").lexically_normal()));
    assert(error.at("original").at("line") == 7 && error.at("original").at("column") == 2);
    const auto& note = error.at("related").at(0);
    assert(note.at("source") == u8(path("build/include/header.hpp").lexically_normal()));
    assert(note.at("line") == 3 && note.at("column") == 0);
    assert(!note.contains("code") && !note.contains("original"));
    assert(!rows.at(1).contains("original"));
    assert(rows.at(2).at("code") == "LNK2019");
    assert(rows.at(2).at("archiveMember") == "codec.obj");
    assert(rows.at(2).at("symbol") == "?decode@@YAHXZ");
    assert(rows.at(2).at("path") == u8(path("build/sample.lib").lexically_normal()));
    assert(!rows.at(2).contains("source"));
    assert(rows.at(3).at("severity") == "fatal error");
    assert(!rows.at(3).contains("path") && !rows.at(3).contains("source"));

    // A line-only diagnostic cannot establish a reported column.
    const auto line_only = native_diagnostic_links(
        "generated/unit.cpp(12): error C1000: failure\n", context);
    assert(!line_only.at("records").at(0).contains("original"));
    context.source_links.push_back({path("generated/unit.cpp"), 12, 4,
                                    path("src/other.cpp2"), 9, 1});
    const auto ambiguous = native_diagnostic_links(
        "generated/unit.cpp(12,4): error C2065: failure\n", context);
    assert(!ambiguous.at("records").at(0).contains("original"));

    const auto leading = native_diagnostic_links(
        "header.hpp(2,8): note: declaration\n"
        "unrelated compiler banner\n"
        "cl : command line warning D9002 : ignoring option\n", {});
    assert(leading.at("records").size() == 1);
    assert(leading.at("records").at(0).at("severity") == "note");
    assert(native_diagnostic_links("", {}).at("records").empty());
}
