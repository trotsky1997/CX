// SPDX-License-Identifier: Apache-2.0
#include "msvc_backend.hpp"
#include "msvc_native_diagnostic_links.hpp"

#include <stdexcept>

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void test_native_build_diagnostic() {
    cx::msvc::NativeDiagnosticContext context;
    context.directory = cx::path("project");
    context.source_links.push_back({cx::path("generated/unit.cpp"), 12, 4,
                                    cx::path("src/unit.cpp2"), 7, 2});
    const auto report = cx::msvc::native_diagnostic_links(
        "generated/unit.cpp(12,4): error C2065: missing name\n"
        "  missing;\n"
        "  ^~~~~~~\n"
        "generated/unit.cpp(4): note: declaration\n"
        "int value;\n"
        "    ^\n", context);
    const auto& row=report.at("records").at(0);
    require(row.at("sourceLine")=="  missing;" && row.at("caretStart")==2, "native caret");
    require(row.at("original").at("line")==7, "Cpp2 source mapping");
    require(row.at("related").at(0).at("caretLength")==1, "native related caret");
}

void test_compiler_excerpt() {
    const cx::Path directory = cx::path("project");
    const cx::string text =
        "main.cpp\r\n"
        "src/main.cpp(12,8): warning C4101: 'value': unreferenced local variable\r\n"
        "int value;\r\n"
        "    ~^~~~\r\n"
        "src/main.cpp(4): note: declaration is here\r\n"
        "int value;\r\n"
        "    ^~~~~\r\n"
        "\r\n"
        "Generating code...\r\n"
        "cl : fatal error C1001: Internal compiler error\r\n";
    const cx::Json result = cx::msvc::diagnostics(text, directory);
    require(result.at("format") == "cx-msvc-diagnostics/1", "format");
    const auto& records = result.at("records");
    require(records.size() == 3, "record count");
    const auto& warning = records.at(0);
    require(warning.at("severity") == "warning", "warning severity");
    require(warning.at("code") == "C4101", "compiler code");
    require(warning.at("line") == "12" && warning.at("column") == "8", "compiler coordinates");
    require(warning.at("raw") == "src/main.cpp(12,8): warning C4101: 'value': unreferenced local variable", "raw diagnostic");
    require(warning.at("sourceLine") == "int value;", "source line");
    require(warning.at("caretLine") == "    ~^~~~", "marker line");
    require(warning.at("caretStart") == 4 && warning.at("caretLength") == 5, "underline range");
    const auto& note = records.at(1);
    require(note.at("relatedTo") == 0, "note relationship");
    require(note.at("line") == "4" && !note.contains("column"), "missing column");
    require(note.at("caretStart") == 4 && note.at("caretLength") == 5, "note range");
    require(records.at(2).at("code") == "C1001" && !records.at(2).contains("sourceLine"), "unlocated error");
    const auto& unparsed = result.at("unparsed");
    require(unparsed.size() == 6, "unparsed count");
    require(unparsed.at(0) == "main.cpp" && unparsed.at(5) == "Generating code...", "unparsed order");
}

void test_adjacency_and_relationships() {
    const cx::Json result = cx::msvc::diagnostics(
        "a.cpp(1): error C2143: syntax error\n"
        "a.cpp(2): warning C4101: unused\n"
        "int x;\n"
        "    ^\n"
        "a.cpp(3): note: first note\n"
        "Building project...\n"
        "\n"
        "    ^\n"
        "a.cpp(4): note: second note\n"
        "int y;\n"
        "    ^^\n"
        "a.cpp(5): error C2065: unknown identifier\n"
        "int z;\n"
        "\n"
        "    ^\n"
        "a.cpp(6): note: third note\n", cx::path("."));
    const auto& records = result.at("records");
    require(records.size() == 6, "adjacency record count");
    require(!records.at(0).contains("sourceLine"), "no attachment across diagnostic");
    require(records.at(1).at("caretStart") == 4, "warning attachment");
    require(records.at(2).at("relatedTo") == 1 && records.at(3).at("relatedTo") == 1, "note indexing");
    require(!records.at(2).contains("sourceLine") && !records.at(3).contains("sourceLine"), "unrelated and invalid markers");
    require(!records.at(4).contains("sourceLine"), "blank line breaks adjacency");
    require(records.at(5).at("relatedTo") == 4, "new primary indexing");
}

void test_ambiguous_display_width() {
    const cx::Json result = cx::msvc::diagnostics(
        "a.cpp(1,9): error C2065: unknown\n"
        "\tint x;\n"
        "\t    ^\n"
        "a.cpp(2): note: detail\n"
        "int \xc3\xa9;\n"
        "    ^~\n", cx::path("."));
    const auto& records = result.at("records");
    require(records.at(0).at("sourceLine") == "\tint x;", "tab source retained");
    require(records.at(0).at("caretLine") == "\t    ^", "tab marker retained");
    require(records.at(0).at("column") == "9", "native column retained");
    require(!records.at(0).contains("caretStart") && !records.at(0).contains("caretLength"), "tab width ambiguous");
    require(records.at(1).at("sourceLine") == "int \xc3\xa9;", "UTF-8 source retained");
    require(!records.at(1).contains("caretStart") && !records.at(1).contains("caretLength"), "UTF-8 width ambiguous");
}

void test_numbered_compiler_excerpt() {
    const auto parsed = cx::msvc::diagnostics(
        "src/main.cpp(12,5): error: use of undeclared identifier 'value'\r\n"
        "   12 | int value;\r\n"
        "      |     ^~~~~\r\n"
        "src/main.cpp(13,4): note: detail\r\n"
        "   14 | another line\r\n"
        "      |    ^\r\n", cx::path("project"));
    const auto& first = parsed.at("records").at(0);
    require(first.at("sourceLine") == "int value;", "numbered source excerpt");
    require(first.at("caretLine") == "    ^~~~~", "numbered caret excerpt");
    require(first.at("caretStart") == 4 && first.at("caretLength") == 5, "numbered caret range");
    require(parsed.at("unparsed").at(0) == "   12 | int value;", "original gutter in tool output");
    require(!parsed.at("records").at(1).contains("sourceLine"), "mismatched gutter line");
}

void test_unrelated_lines() {
    const cx::Json result = cx::msvc::diagnostics(
        "warning C4996: unlocated\n"
        "int x;\n"
        "    ^\n"
        "a.cpp(7): error C2143: syntax error\n"
        "int x;\n"
        "    ^ additional text\n"
        "a.cpp(8): note: detail\n"
        "int y;\n"
        "    ~~~~\n", cx::path("."));
    const auto& records = result.at("records");
    for (const auto& record : records) require(!record.contains("sourceLine"), "invalid excerpt rejected");
    require(result.at("unparsed").size() == 6, "unparsed preserved");
}

} // namespace

int main() {
    test_native_build_diagnostic();
    test_compiler_excerpt();
    test_adjacency_and_relationships();
    test_ambiguous_display_width();
    test_unrelated_lines();
    test_numbered_compiler_excerpt();
    return 0;
}
