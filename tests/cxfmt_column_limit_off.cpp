// SPDX-License-Identifier: Apache-2.0
#include "cxfmt.hpp"
#include <cassert>
#include <string>
int main() {
    using namespace cx::fmt;
    const std::string source = "f(abcdefghijklmno,second_argument,third_argument);";
    Style off;
    off.column_limit = 0;
    const auto unlimited = format(source, Language::cpp, off);
    assert(unlimited.ok);
    assert(unlimited.text == "f(abcdefghijklmno, second_argument, third_argument);\n");
    assert(apply_edits(source, unlimited.edits) == unlimited.text);
    assert(format(unlimited.text, Language::cpp, off).edits.empty());
    const auto initializer = format("int values[]={100000,200000,300000};", Language::cpp, off);
    assert(initializer.ok && initializer.text.find("100000, 200000, 300000") != std::string::npos);
    const auto structural = format("int f(){return 0;}", Language::cpp, off);
    assert(structural.ok && structural.text == "int f() {\n    return 0;\n}\n");
    Style limited = off;
    limited.column_limit = 20;
    const auto wrapped = format(source, Language::cpp, limited);
    assert(wrapped.ok && wrapped.text.find(",\n    second_argument") != std::string::npos);
    limited.column_limit = 19;
    assert(!format(source, Language::cpp, limited).ok);
    limited.column_limit = 1001;
    assert(!format(source, Language::cpp, limited).ok);
}
