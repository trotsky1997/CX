// SPDX-License-Identifier: Apache-2.0
#include "msvc_backend.hpp"

#include <stdexcept>

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void test_colon_locations() {
    const auto directory = cx::path("project");
    const auto result = cx::msvc::diagnostics(
        "C:\\work dir\\main.cpp:12:8: error: unknown name: value\r\n"
        "src/my file.cpp:4: note: declared here\r\n"
        "src/other.cpp:20:3: warning: unused value\r\n"
        "D:/source dir/header.hpp:7: note: included here\r\n"
        "relative.cpp:9: fatal error: cannot open file\r\n", directory);
    require(result.at("format") == "cx-msvc-diagnostics/1", "format");
    const auto& records = result.at("records");
    require(records.size() == 5 && result.at("unparsed").empty(), "colon record count");
    const auto& error = records.at(0);
    require(error.at("path") == cx::u8(cx::path("C:\\work dir\\main.cpp").lexically_normal()), "drive path");
    require(error.at("line") == "12" && error.at("column") == "8", "error coordinates");
    require(error.at("severity") == "error" && error.at("message") == "unknown name: value", "error text");
    require(error.at("raw") == "C:\\work dir\\main.cpp:12:8: error: unknown name: value", "raw error");
    require(error.at("source") == "compatibility-text" && error.at("index") == 0, "record metadata");
    const auto& note = records.at(1);
    require(note.at("path") == cx::u8((directory / cx::path("src/my file.cpp")).lexically_normal()), "relative path");
    require(note.at("line") == "4" && !note.contains("column"), "no column");
    require(note.at("severity") == "note" && note.at("relatedTo") == 0, "related note");
    require(records.at(2).at("severity") == "warning" && records.at(2).at("column") == "3", "warning");
    require(records.at(3).at("path") == cx::u8(cx::path("D:/source dir/header.hpp").lexically_normal()), "slash drive path");
    require(records.at(3).at("relatedTo") == 2, "warning note");
    require(records.at(4).at("severity") == "fatal error" && !records.at(4).contains("column"), "fatal error");
}

void test_unparsed_and_mixed_formats() {
    const auto result = cx::msvc::diagnostics(
        "Building project...\n"
        "C:\\work\\main.cpp\n"
        "C:12: error: missing path\n"
        "status:12: ready\n"
        "src/a.cpp:abc: error: invalid line\n"
        "src/a.cpp:12:x: warning: invalid column\n"
        "src/a.cpp(3,2): error C2065: unknown\n"
        "src/a.cpp:5: note: declared here\n"
        "src/a.cpp:8:4: warning: unused\n"
        "src/a.cpp(9): note: detail\n"
        "cl : fatal error C1001: internal error\n"
        "error: unlocated\n", cx::path("."));
    const auto& unparsed = result.at("unparsed");
    require(unparsed.size() == 6, "unparsed count");
    require(unparsed.at(0) == "Building project..." && unparsed.at(2) == "C:12: error: missing path", "unparsed order");
    const auto& records = result.at("records");
    require(records.size() == 6, "mixed count");
    require(records.at(0).at("code") == "C2065" && records.at(0).at("column") == "2", "parenthesized error");
    require(records.at(1).at("relatedTo") == 0, "colon note after MSVC error");
    require(records.at(3).at("relatedTo") == 2 && records.at(3).at("line") == "9", "MSVC note after colon warning");
    require(records.at(4).at("code") == "C1001" && !records.at(4).contains("path"), "unlocated fatal error");
    require(records.at(5).at("message") == "unlocated", "unlocated error");
}

void test_colon_excerpt() {
    const auto result = cx::msvc::diagnostics(
        "src/a.cpp:12:5: error: unknown\n"
        "   12 | int value;\n"
        "      |     ^~~~~\n"
        "src/a.cpp:13: note: detail\n"
        "int other;\n"
        "    ^\n", cx::path("project"));
    const auto& records = result.at("records");
    require(records.at(0).at("sourceLine") == "int value;" && records.at(0).at("caretLength") == 5, "numbered excerpt");
    require(records.at(1).at("caretStart") == 4 && records.at(1).at("relatedTo") == 0, "note excerpt");
    require(result.at("unparsed").size() == 4, "excerpt lines preserved");
}

} // namespace

int main() {
    test_colon_locations();
    test_unparsed_and_mixed_formats();
    test_colon_excerpt();
    return 0;
}
