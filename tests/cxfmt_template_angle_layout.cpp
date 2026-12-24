// SPDX-License-Identifier: Apache-2.0
#include "cxfmt.hpp"
#include <source_location>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using namespace cx::fmt;

void expect_layout(std::string_view source, std::string_view expected,
                   const std::source_location& location = std::source_location::current()) {
    const auto result = cx::fmt::format(source, Language::cpp);
    if (!result.ok || result.text != expected) {
        throw std::runtime_error(std::string(location.file_name()) + ':' +
            std::to_string(location.line()) + "\nExpected:\n" + std::string(expected) +
            "\nActual:\n" + result.text);
    }
    if (apply_edits(source, result.edits) != result.text)
        throw std::runtime_error("Incorrect edits");
    const auto second = cx::fmt::format(result.text, Language::cpp);
    if (!second.ok || second.text != result.text || !second.edits.empty())
        throw std::runtime_error("Template layout is not idempotent");
}

void type_layout() {
    expect_layout("std::vector<int> values;", "std::vector<int> values;\n");
    expect_layout("std::vector < int > values;", "std::vector<int> values;\n");
    expect_layout("std::vector<std::pair<int,int>> values;",
                  "std::vector<std::pair<int, int>> values;\n");
    expect_layout("std::vector < std::pair < int , int > > values;",
                  "std::vector<std::pair<int, int>> values;\n");
    expect_layout("std::map<int,std::vector<double>> values;",
                  "std::map<int, std::vector<double>> values;\n");
    expect_layout("template<typename T> struct Box;",
                  "template <typename T> struct Box;\n");
    expect_layout("template<class T,class U> struct Pair;",
                  "template <class T, class U> struct Pair;\n");
    expect_layout("template<typename T=int> struct Box;",
                  "template <typename T = int> struct Box;\n");
    expect_layout("Box<int> value;", "Box<int> value;\n");
    expect_layout("std::vector<int>::iterator it;", "std::vector<int>::iterator it;\n");
}

void call_layout() {
    expect_layout("auto x=make<int>(1);", "auto x = make<int>(1);\n");
    expect_layout("auto x=std::make_pair<int,int>(1,2);",
                  "auto x = std::make_pair<int, int>(1, 2);\n");
    expect_layout("auto x=static_cast<int>(value);", "auto x = static_cast<int>(value);\n");
    expect_layout("auto x=static_cast<std::vector<int>>(value);",
                  "auto x = static_cast<std::vector<int>>(value);\n");
    expect_layout("T::template get<int>();", "T::template get<int>();\n");
}

void expression_layout() {
    expect_layout("bool x=a<b;", "bool x = a < b;\n");
    expect_layout("bool x=a>b;", "bool x = a > b;\n");
    expect_layout("bool x=a<b&&c>d;", "bool x = a < b && c > d;\n");
    expect_layout("bool x=a < b > c;", "bool x = a < b > c;\n");
    expect_layout("for(int i=0;i<3;++i){f(i);}",
                  "for (int i = 0; i < 3; ++i) {\n    f(i);\n}\n");
    expect_layout("for(int i=0;i<limit;++i){f(i);}",
                  "for (int i = 0; i < limit; ++i) {\n    f(i);\n}\n");
    expect_layout("auto x=a<<2;auto y=b>>1;", "auto x = a << 2;\nauto y = b >> 1;\n");
    expect_layout("auto x=(a<b)?a:b;", "auto x = (a < b) ? a : b;\n");
    expect_layout("auto x=std::integral_constant<int,(8>>1)>{};",
                  "auto x = std::integral_constant<int, (8 >> 1)>{};\n");
}

void spelling_preservation() {
    const std::string directive = "#define WRAP(x) x < int > ( x )\n";
    const std::string raw = "R\"tag(std::vector < int >)tag\"";
    const auto result = cx::fmt::format(directive + "auto s=" + raw + ";", Language::cpp);
    if (!result.ok || !result.text.starts_with(directive) || result.text.find(raw) == std::string::npos)
        throw std::runtime_error("Changed directive or literal spelling");
    const auto macro = cx::fmt::format("WRAP(  a<b  );", Language::cpp);
    if (!macro.ok || macro.text.find("WRAP(  a<b  )") == std::string::npos)
        throw std::runtime_error("Changed macro spelling");
    const auto commented = cx::fmt::format("std::vector</* keep */int> values;", Language::cpp);
    if (!commented.ok || commented.text.find("/* keep */") == std::string::npos)
        throw std::runtime_error("Changed comment spelling");
    const auto again = cx::fmt::format(commented.text, Language::cpp);
    if (!again.ok || !again.edits.empty()) throw std::runtime_error("Comment layout is not idempotent");
}
} // namespace

int main() {
    type_layout();
    call_layout();
    expression_layout();
    spelling_preservation();
}
