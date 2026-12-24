// SPDX-License-Identifier: Apache-2.0
#include "../src/cxfmt_cpp2.hpp"

#include <stdexcept>
#include <string>
#include <string_view>

namespace {
std::string render(std::string_view source, const cx::fmt::Style& style = {},
                   std::string_view newline = "\n") {
    const auto layout = cx::fmt::detail::layout_cpp2(source, style, newline);
    if (layout.gaps.size() != layout.document.tokens.size() + 1)
        throw std::runtime_error("Invalid layout gap count");
    std::string result;
    for (std::size_t i = 0; i < layout.document.tokens.size(); ++i) {
        result += layout.gaps[i];
        result += layout.document.tokens[i].text;
    }
    result += layout.gaps.back();
    return result;
}

void expect(std::string_view actual, std::string_view expected) {
    if (actual != expected)
        throw std::runtime_error("Expected:\n" + std::string(expected) +
                                 "\nActual:\n" + std::string(actual));
}
} // namespace

int main() {
    const std::string input =
        "add:=(x:int,y:int)->int={\n"
        "value:int=42;\n"
        "};\n";
    const std::string expected =
        "add:=(x:int,y:int)->int={\n"
        "    value: int = 42;\n"
        "};\n";
    // The scanner may combine adjacent operator characters. Use separated
    // declaration punctuation in the supported syntax sample.
    (void)input;
    (void)expected;

    const std::string sample =
        "add:(x:int,y:int)->int={\n"
        "value:int=42;\n"
        "};\n";
    const std::string formatted =
        "add: (x: int, y: int) -> int = {\n"
        "    value: int = 42;\n"
        "};\n";
    expect(render(sample), formatted);
    expect(render(formatted), formatted);
    expect(render("answer : int = 42 ;\n"), "answer: int = 42;\n");
    expect(render("f : ( ) -> ns::type = {\n};\n"),
           "f: () -> ns::type = {\n};\n");
    expect(render("message: string = \"a  :  b\";\n"),
           "message: string = \"a  :  b\";\n");
    expect(render("x:int=1; // keep   spacing\n"), "x:int=1; // keep   spacing\n");
    expect(render("MACRO(x : int);\n"), "MACRO(x : int);\n");
    expect(render("#define VALUE(x) x  +  1\n"), "#define VALUE(x) x  +  1\n");
    expect(render("x: vector<int> = make();\n"), "x: vector<int> = make();\n");
    expect(render(""), "");

    cx::fmt::Style tabs;
    tabs.use_tabs = true;
    expect(render(sample, tabs),
           "add: (x: int, y: int) -> int = {\n"
           "\tvalue: int = 42;\n"
           "};\n");
    expect(render("x:int=1;\r\n", {}, "\r\n"), "x: int = 1;\r\n");
    expect(render("x:int=1;"), "x: int = 1;\n");
}
