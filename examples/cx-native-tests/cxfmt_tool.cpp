// SPDX-License-Identifier: Apache-2.0
#include <cxfmt.hpp>
#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <algorithm>
#include <iostream>
#include <cx/json_profile.hpp>
#include <string>
#include <vector>

namespace {

void check_edits(const std::string& source, const cx::fmt::Result& result) {
    auto edits = result.edits;
    std::stable_sort(edits.begin(), edits.end(), [](const auto& a, const auto& b) {
        return a.range.begin < b.range.begin;
    });
    std::size_t end = 0;
    for (const auto& edit : edits) {
        CX_REQUIRE(edit.range.begin >= end);
        CX_REQUIRE(edit.range.end >= edit.range.begin);
        CX_REQUIRE(edit.range.end <= source.size());
        end = edit.range.end;
    }
    // Every range refers to the original input. Apply from the end so that
    // replacements of different lengths cannot shift earlier coordinates.
    std::string rebuilt = source;
    for (auto it = edits.rbegin(); it != edits.rend(); ++it) {
        rebuilt.replace(it->range.begin, it->range.end - it->range.begin,
                        it->replacement);
    }
    CX_CHECK(rebuilt == result.text);
    CX_CHECK(cx::fmt::apply_edits(source, result.edits) == result.text);
}

void check_formatted(const std::string& source, cx::fmt::Language language) {
    const auto result = cx::fmt::format(source, language);
    CX_REQUIRE(result.ok);
    CX_CHECK(result.text != source);
    check_edits(source, result);
    const auto again = cx::fmt::format(result.text, language);
    CX_REQUIRE(again.ok);
    CX_CHECK(again.text == result.text);
    check_edits(result.text, again);
}

CX_TEST("cxfmt", "cpp_format") {
    const std::string source =
        "int add(int a,int b){\n"
        "return a+b;\n"
        "}\n";
    check_formatted(source, cx::fmt::Language::cpp);
    const auto result = cx::fmt::format(source, cx::fmt::Language::cpp);
    CX_REQUIRE(result.ok);
    CX_CHECK(result.text.find("add") != std::string::npos);
    CX_CHECK(result.text.find("return") != std::string::npos);
    CX_CHECK(result.text.find("    return") != std::string::npos);
    std::cout << nlohmann::json{{"formatted",result.text},{"edits",result.edits.size()}}.dump();
}

CX_TEST("cxfmt", "cpp2_format") {
    const std::string source =
        "add :(a :int,b:int)->int={\n"
        "return a+b;\n"
        "}\n";
    check_formatted(source, cx::fmt::Language::cpp2);
    const auto result = cx::fmt::format(source, cx::fmt::Language::cpp2);
    CX_REQUIRE(result.ok);
    // Cpp2 normalizes recognized declarations but preserves opaque body lines.
    CX_CHECK(result.text == "add: (a: int, b: int) -> int = {\nreturn a+b;\n}\n");
    std::cout << nlohmann::json{{"formatted",result.text},{"edits",result.edits.size()}}.dump();
}

CX_TEST("cxfmt", "original_coordinates") {
    const std::string source =
        "int first(){return 1;}\n"
        "\n"
        "int second(){return 2;}\n";
    const auto result = cx::fmt::format(source, cx::fmt::Language::cpp);
    CX_REQUIRE(result.ok);
    CX_REQUIRE(!result.edits.empty());
    check_edits(source, result);
    CX_CHECK(result.text.find("first") != std::string::npos);
    CX_CHECK(result.text.find("second") != std::string::npos);
    auto edits=nlohmann::json::array();
    for (const auto& e : result.edits) edits.push_back({{"begin",e.range.begin},{"end",e.range.end},{"replacement",e.replacement}});
    std::cout << nlohmann::json{{"formatted",result.text},{"edits",edits}}.dump();
}

CX_TEST("cxfmt", "malformed_cpp_string") {
    const std::string source = "const char* value = \"unterminated\n";
    const auto result = cx::fmt::format(source, cx::fmt::Language::cpp);
    CX_CHECK(!result.ok);
    CX_REQUIRE(!result.diagnostics.empty());
    auto diags=nlohmann::json::array();
    for (const auto& d : result.diagnostics)
        diags.push_back({{"code",d.code},{"begin",d.range.begin},{"end",d.range.end},{"line",d.position.line},{"column",d.position.column},{"error",d.error}});
    std::cout << nlohmann::json{{"ok",result.ok},{"diagnostics",diags}}.dump();
}

CX_TEST("cxfmt", "malformed_cpp2_string") {
    const std::string source = "value: () -> std::string = {\nreturn \"unterminated\n";
    const auto result = cx::fmt::format(source, cx::fmt::Language::cpp2);
    CX_CHECK(!result.ok);
    CX_REQUIRE(!result.diagnostics.empty());
    auto diags=nlohmann::json::array();
    for (const auto& d : result.diagnostics)
        diags.push_back({{"code",d.code},{"begin",d.range.begin},{"end",d.range.end},{"line",d.position.line},{"column",d.position.column},{"error",d.error}});
    std::cout << nlohmann::json{{"ok",result.ok},{"diagnostics",diags}}.dump();
}

} // namespace

int main(int argc, char** argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
