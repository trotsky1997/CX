// SPDX-License-Identifier: Apache-2.0
#include "../src/cxfmt_internal.hpp"
#include <iostream>
#include <source_location>
#include <stdexcept>
#include <string>
#include <vector>

using namespace cx::fmt;
using namespace cx::fmt::detail;
namespace {
void require(bool condition, const std::source_location& location = std::source_location::current()) {
    if (!condition) throw std::runtime_error(std::string("CXFMT lexer unit failed at ") + location.file_name() + ':' + std::to_string(location.line()));
}
struct Expected { Kind kind; std::string_view text; bool disabled = false; };
void tokens(std::string_view source, const std::vector<Expected>& expected) {
    const auto doc = lex_cpp(source, {});
    require(doc.diagnostics.empty());
    require(doc.tokens.size() == expected.size());
    std::size_t last = 0;
    for (std::size_t i = 0; i < expected.size(); ++i) {
        const auto& t = doc.tokens[i];
        require(t.begin >= last && t.end > t.begin && t.end <= source.size());
        require(t.kind == expected[i].kind && t.text == expected[i].text && t.disabled == expected[i].disabled);
        require(t.text.data() == source.data()+t.begin && t.text.size() == t.end-t.begin);
        last = t.end;
    }
}
void identifiers_and_numbers() {
    tokens("alpha _x a1 caf\xc3\xa9 \\u03b1 42 1'000 0xffULL .5 1.2e-3 0x1.fp+2 12_km", {
        {Kind::word,"alpha"}, {Kind::word,"_x"}, {Kind::word,"a1"}, {Kind::word,"caf\xc3\xa9"},
        {Kind::word,"\\u03b1"}, {Kind::number,"42"}, {Kind::number,"1'000"}, {Kind::number,"0xffULL"},
        {Kind::number,".5"}, {Kind::number,"1.2e-3"}, {Kind::number,"0x1.fp+2"}, {Kind::number,"12_km"}
    });
    tokens("answer:(x:int)->int={x+1;}", {
        {Kind::word,"answer"}, {Kind::punctuation,":"}, {Kind::punctuation,"("},
        {Kind::word,"x"}, {Kind::punctuation,":"}, {Kind::word,"int"}, {Kind::punctuation,")"},
        {Kind::punctuation,"->"}, {Kind::word,"int"}, {Kind::punctuation,"="}, {Kind::punctuation,"{"},
        {Kind::word,"x"}, {Kind::punctuation,"+"}, {Kind::number,"1"}, {Kind::punctuation,";"}, {Kind::punctuation,"}"}
    });
}
void literals_and_operators() {
    const std::string raw = "u8R\"tag(first\r\n\\\" second)tag\"_suffix";
    const std::string input = raw + " L'\\\'' u\"a\\\"b\" U'\\n' R\"(x)\" \"x\"s";
    tokens(input, {{Kind::literal,raw}, {Kind::literal,"L'\\\''"}, {Kind::literal,"u\"a\\\"b\""},
        {Kind::literal,"U'\\n'"}, {Kind::literal,"R\"(x)\""}, {Kind::literal,"\"x\"s"}});
    tokens("<=> >>= ->* ... :: ++ && => <::T", {
        {Kind::punctuation,"<=>"}, {Kind::punctuation,">>="}, {Kind::punctuation,"->*"},
        {Kind::punctuation,"..."}, {Kind::punctuation,"::"}, {Kind::punctuation,"++"},
        {Kind::punctuation,"&&"}, {Kind::punctuation,"=>"}, {Kind::punctuation,"<"},
        {Kind::punctuation,"::"}, {Kind::word,"T"}
    });
    tokens("\"a\\\r\nb\"", {{Kind::literal,"\"a\\\r\nb\""}});
}
void comments_directives_and_markers() {
    tokens(" \t#define X(a) \\\r\n (a)\r\n/* hi */\r\n// cxfmt: off\r\nint  x;\r\n// cxfmt: on\r\nint y;", {
        {Kind::directive,"#define X(a) \\\r\n (a)"}, {Kind::block_comment,"/* hi */"},
        {Kind::line_comment,"// cxfmt: off",true}, {Kind::word,"int",true}, {Kind::word,"x",true},
        {Kind::punctuation,";",true}, {Kind::line_comment,"// cxfmt: on",true},
        {Kind::word,"int"}, {Kind::word,"y"}, {Kind::punctuation,";"}
    });
    tokens("x # y\n// comment\\\ncontinued\n/* cxfmt: off */ x /* cxfmt: on */ y", {
        {Kind::word,"x"}, {Kind::punctuation,"#"}, {Kind::word,"y"},
        {Kind::line_comment,"// comment\\\ncontinued"}, {Kind::block_comment,"/* cxfmt: off */",true},
        {Kind::word,"x",true}, {Kind::block_comment,"/* cxfmt: on */",true}, {Kind::word,"y"}
    });
    tokens("\xef\xbb\xbf  #pragma once\r\n", {{Kind::directive,"#pragma once"}});
    tokens("MACRO(  1, f(2) )", {{Kind::opaque,"MACRO(  1, f(2) )"}});
    tokens("// fmt: off\nint  x;\n// fmt: on", {{Kind::line_comment,"// fmt: off",true}, {Kind::word,"int",true}, {Kind::word,"x",true}, {Kind::punctuation,";",true}, {Kind::line_comment,"// fmt: on",true}});
    tokens("", {});
    tokens(" \r\n\t", {});
}
void diagnostics() {
    for (const auto& item : std::vector<std::pair<std::string, std::string>>{
            {"/* unclosed", "CXFMT101"}, {"R\"tag(unclosed", "CXFMT102"},
            {"\"open\r\n", "CXFMT103"}, {"'x", "CXFMT103"}}) {
        const auto doc = lex_cpp(item.first, {});
        require(doc.diagnostics.size() == 1);
        const auto& d = doc.diagnostics.front();
        require(d.code == item.second && d.error && !d.message.empty());
        require(d.range.begin == 0 && d.range.end <= item.first.size());
        require(d.position.line == 1 && d.position.column == 1);
    }
    const auto doc = lex_cpp("\r\n  \"open", {});
    require(doc.diagnostics.size() == 1);
    require(doc.diagnostics[0].position.line == 2 && doc.diagnostics[0].position.column == 3);
}
} // namespace
int main() {
    try {
        identifiers_and_numbers();
        literals_and_operators();
        comments_directives_and_markers();
        diagnostics();
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
    return 0;
}
