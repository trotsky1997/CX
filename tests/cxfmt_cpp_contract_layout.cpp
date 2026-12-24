// SPDX-License-Identifier: Apache-2.0
#include "../src/cxfmt_cpp_contract_layout.hpp"

#include <cassert>
#include <string>

using namespace cx::fmt;
using namespace cx::fmt::detail;

// Exercise the contract pass with source-owned tokens and original gaps.
static std::string format_contracts(const std::string& source, const Style& style = {},
                                    std::string_view newline = "\n") {
    Layout layout;
    layout.document = lex_cpp(source, style);
    std::size_t pos = 0;
    for (const auto& token : layout.document.tokens) {
        layout.gaps.push_back(source.substr(pos, token.begin - pos));
        pos = token.end;
    }
    layout.gaps.push_back(source.substr(pos));
    layout_cpp_contracts(layout, source, style, newline);
    std::string result;
    for (std::size_t i = 0; i < layout.document.tokens.size(); ++i) {
        result += layout.gaps[i];
        result += layout.document.tokens[i].text;
    }
    return result + layout.gaps.back();
}

static void declarations() {
    const std::string input = "int f(int x) pre( x > 0 ) post( r: r > 0 );\n";
    const std::string expected = "int f(int x) pre (x > 0) post (r: r > 0);\n";
    assert(format_contracts(input) == expected);
    assert(format_contracts(expected) == expected);
    assert(format_contracts("void f() noexcept pre( ok() );") ==
           "void f() noexcept pre (ok());");
    assert(format_contracts("void f() noexcept(false) pre( ok() );") ==
           "void f() noexcept(false) pre (ok());");
    assert(format_contracts("int f() post( true );") == "int f() post (true);");
}

static void assertions() {
    const std::string input = "void f() { contract_assert( x > 0 ); }\n";
    const std::string expected = "void f() { contract_assert (x > 0); }\n";
    assert(format_contracts(input) == expected);
    assert(format_contracts(expected) == expected);
    assert(format_contracts("void f() { contract_assert( check( x ) ); }") ==
           "void f() { contract_assert (check( x )); }");
}

static void style_and_lines() {
    Style style;
    style.indent_width = 2;
    style.continuation_indent = 3;
    style.column_limit = 24;
    const std::string input = "void f() {\n  contract_assert(very_long_predicate(x));\n}\n";
    const std::string expected = "void f() {\n  contract_assert (\r\n       very_long_predicate(x)\r\n  );\n}\n";
    assert(format_contracts(input, style, "\r\n") == expected);
    style.break_blocks = false;
    assert(format_contracts(input, style) ==
           "void f() {\n  contract_assert (very_long_predicate(x));\n}\n");
    style.column_limit = 100;
    style.use_tabs = true;
    const auto multiline = "void f() {\n\tcontract_assert(\n x > 0\n );\n}\n";
    const auto out = format_contracts(multiline, style);
    assert(out.find("\n\t   x > 0\n\t);") != std::string::npos);
    assert(format_contracts(out, style) == out);
}

static void preservation() {
    Style style;
    style.macros.push_back("CHECK");
    const std::string input = "#define pre(x) x\n"
        "#define CHECK(x) contract_assert(x)\n"
        "auto s = R\"tag(pre( x ) contract_assert( y ))tag\";\n"
        "void f() { CHECK( contract_assert( x ) ); }\n"
        "void g() { contract_assert( /* keep */ x ); }\n"
        "void h() { object.contract_assert( x ); }\n";
    const auto out = format_contracts(input, style);
    assert(out.find("#define pre(x) x\n") != std::string::npos);
    assert(out.find("#define CHECK(x) contract_assert(x)\n") != std::string::npos);
    assert(out.find("R\"tag(pre( x ) contract_assert( y ))tag\"") != std::string::npos);
    assert(out.find("CHECK( contract_assert( x ) );") != std::string::npos);
    assert(out.find("/* keep */ x") != std::string::npos);
    assert(out.find("object.contract_assert( x );") != std::string::npos);
    const std::string incomplete = "int f() pre( x;\n";
    assert(format_contracts(incomplete) == incomplete);
}

int main() {
    declarations();
    assertions();
    style_and_lines();
    preservation();
}
