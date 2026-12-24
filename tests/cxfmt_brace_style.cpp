// SPDX-License-Identifier: Apache-2.0
#include "cxfmt.hpp"
#include <cassert>
#include <string>

int main() {
    using namespace cx::fmt;
    const std::string input="int f(int n){if(n){return 1;}else{return 0;}}";
    Style style;
    style.brace_style=BraceStyle::allman;
    const auto result=format(input,Language::cpp,style);
    assert(result.ok);
    assert(result.text.find("int f(int n)\n{")!=std::string::npos);
    assert(result.text.find("if (n)\n    {")!=std::string::npos);
    assert(result.text.find("}\n    else\n    {")!=std::string::npos);
    Style attached; attached.brace_style=BraceStyle::attach;
    const auto joined=format(result.text,Language::cpp,attached);
    assert(joined.ok && joined.text.find("int f(int n) {")!=std::string::npos);
    const auto initializer=format("int values[]{1,2,3};",Language::cpp,style);
    assert(initializer.ok && initializer.text.find("{1, 2, 3}")!=std::string::npos);
    const auto macros=format("#define BLOCK(x) do{ x; }while(0)\nint f(){return 4;}",Language::cpp,style);
    assert(macros.ok && macros.text.find("#define BLOCK(x) do{ x; }while(0)")!=std::string::npos);
    const auto parsed=parse_config("[style]\nbrace-style = \"allman\"\n");
    assert(parsed.ok && parsed.style.brace_style==BraceStyle::allman);
}
