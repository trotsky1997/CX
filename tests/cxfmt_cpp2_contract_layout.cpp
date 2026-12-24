// SPDX-License-Identifier: Apache-2.0
#include "../src/cxfmt_cpp2_contract_layout.hpp"
#include "../src/cxfmt_cpp2_parameter_modes.hpp"

#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using namespace cx::fmt;
using namespace cx::fmt::detail;

void expect(bool condition, std::string_view message) {
    if (!condition) throw std::runtime_error(std::string(message));
}

std::string format_contracts(std::string_view source, const Style& style = {}) {
    Layout layout;
    layout.document = lex_cpp(source, style);
    const auto& tokens = layout.document.tokens;
    for (std::size_t i = 0; i <= tokens.size(); ++i) {
        const auto begin = i ? tokens[i - 1].end : 0;
        const auto end = i < tokens.size() ? tokens[i].begin : source.size();
        layout.gaps.emplace_back(source.substr(begin, end - begin));
    }
    layout_cpp2_contracts(layout, style);
    std::string result;
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        result += layout.gaps[i];
        result += tokens[i].text;
    }
    result += layout.gaps.back();
    return result;
}

void check(std::string_view source, std::string_view expected) {
    const auto result = format_contracts(source);
    expect(result == expected, "contract layout differs");
    expect(format_contracts(result) == result, "contract layout must be stable");
}
} // namespace

int main() {
    check("f: (in x: int)pre ( x > 0 )post < result > ( result > x );\n",
          "f: (in x: int) pre(x > 0) post<result>(result > x);\n");
    check("f: () -> int pre ( ( x  + y ) > call(a,  b[ i ]) ) = 1 ;\r\n",
          "f: () -> int pre(( x  + y ) > call(a,  b[ i ])) = 1;\r\n");
    check("f: () post < value > ( value > 0 )= {\n",
          "f: () post<value>(value > 0) = {\n");
    check("f: () pre(  x  &&  ( y )  );\n",
          "f: () pre(x  &&  ( y ));\n");
    check("f: () pre(x);\r\ng: () post(r);\n",
          "f: () pre(x);\r\ng: () post(r);\n");

    for (const std::string source : {
             "f: () pre ( x ) // keep\n",
             "f: () pre ( x /* keep */ ) ;\n",
             "f: () pre ( MACRO(x) ) ;\n",
             "#define KEEP(x) x\r\n",
             "f: () pre ( x\n && y );\n",
             "f: () pre ( x ] );\n",
             "f: () pre ( x ) post < > ( y );\n",
             "f: () pre ( x ) post ( y ) extra;\n",
             "f: () pre ( x ) pre ( y );\n",
             "f: () pre < x > ( x );\n",
             "f: () pre ( );\n"})
        expect(format_contracts(source) == source, "unsupported or protected line changed");

    Style style;
    style.macros.push_back("check_macro");
    const std::string protected_macro = "f: () pre ( check_macro(x) ) ;\n";
    expect(format_contracts(protected_macro, style) == protected_macro,
           "configured macro must be protected");

    const auto modes = plan_cpp2_parameter_modes("f:(in x:int) pre(x>0) post(r>0)={};\n");
    expect(modes.supported, "parameter modes should recognize contracts");
    check("f:(in x:int)pre ( x>0 ) post ( r>0 );\n",
          "f:(in x:int) pre(x>0) post(r>0);\n");
}
