// SPDX-License-Identifier: Apache-2.0
#include "../src/cxfmt_initializer_layout.hpp"
#include <cassert>
#include <stdexcept>
#include <string>

using namespace cx::fmt;
namespace {
std::string render(std::string_view source, const Style& style = {},
                   std::string_view newline = "\n") {
    auto layout = detail::layout_cpp(source, Language::cpp, style, newline);
    detail::layout_initializers(layout, source, style, newline);
    const auto& tokens = layout.document.tokens;
    assert(layout.gaps.size() == tokens.size() + 1);
    std::string result;
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        result += layout.gaps[i];
        result += tokens[i].text;
    }
    result += layout.gaps.back();
    return result;
}
void expect(std::string_view source, std::string_view expected, const Style& style = {},
            std::string_view newline = "\n") {
    const auto result = render(source, style, newline);
    if (result != expected) throw std::runtime_error("Expected: " + std::string(expected) + "\nActual: " + result);
    assert(render(result, style, newline) == result);
}
}

int main() {
    Style style;
    style.final_newline = false;
    expect("int a[]={1,2,3};", "int a[] = { 1, 2, 3 };", style);
    expect("Point p{.x=1,.y=2};", "Point p { .x = 1, .y = 2 };", style);
    expect("int a[][2]={{1,2},{3,4}};", "int a[][2] = { { 1, 2 }, { 3, 4 } };", style);
    expect("int a[]={};", "int a[] = {};", style);
    expect("int a[]={1,2,};", "int a[] = { 1, 2, };", style);
    expect("int a[]={f(1,2),3};", "int a[] = { f(1, 2), 3 };", style);
    expect("int a[]={1, /* note */ 2};", "int a[] = { 1, /* note */ 2 };", style);
    expect("int a[]={\n1,\n2\n};", "int a[] = {\n    1,\n    2\n};", style);
    expect("int a[]={\n1, // note\n2\n};", "int a[] = {\n    1, // note\n    2\n};", style);
    Style narrow = style;
    narrow.column_limit = 20;
    expect("int a[]={111,222,333};", "int a[] = {\n    111,\n    222,\n    333\n};", narrow);
    Style tabs = style;
    tabs.use_tabs = true;
    tabs.indent_width = 4;
    expect("int a[]={\r\n1,\r\n2\r\n};", "int a[] = {\r\n\t1,\r\n\t2\r\n};", tabs, "\r\n");
    const std::string raw = "R\"tag(a, { b }\n#define X 1)tag\"";
    const auto raw_result = render("const char* s[]={" + raw + ",\"x\"};", style);
    assert(raw_result.find(raw) != std::string::npos);
    const std::string directive = "#define ITEMS \\\n  {1,2} \\\n  {3,4}\n";
    const auto directive_result = render(directive + "int a[]={1,2};", style);
    assert(directive_result.find(directive) != std::string::npos);
    const auto conditional = render("int a[]={\n#if FLAG\n1,2\n#else\n3,4\n#endif\n};", style);
    assert(conditional.find("#if FLAG\n") != std::string::npos);
    assert(conditional.find("#else\n") != std::string::npos);
    assert(conditional.find("#endif\n") != std::string::npos);
    // Ordinary function and control blocks retain the existing block layout.
    const std::string blocks = "void f() { if (x) { return; } }";
    const auto baseline = detail::layout_cpp(blocks, Language::cpp, style, "\n");
    auto adjusted = baseline;
    detail::layout_initializers(adjusted, blocks, style, "\n");
    assert(adjusted.gaps == baseline.gaps);
}
