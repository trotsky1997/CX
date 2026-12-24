// SPDX-License-Identifier: Apache-2.0
#include "cxfmt.hpp"
#include "../src/cxfmt_json.hpp"
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace cx::fmt;
namespace {
void require(bool condition, const std::source_location& location = std::source_location::current()) {
    if (!condition) throw std::runtime_error(std::string("CXFMT unit failed at ") + location.file_name() + ':' + std::to_string(location.line()));
}
void equals(std::string_view source, Language language, std::string_view expected, Style style = {}) {
    const auto result = cx::fmt::format(source, language, style);
    require(result.ok);
    if(result.text!=expected) throw std::runtime_error("Source:\n"+std::string(source)+"\nExpected:\n"+std::string(expected)+"\nActual:\n"+result.text);
    require(apply_edits(source, result.edits) == result.text);
    const auto second = cx::fmt::format(result.text, language, style);
    require(second.ok && second.edits.empty() && second.text == result.text);
}
void frontend_capability_scope() {
    const auto capabilities = cx::fmt::json_detail::capabilities();
    require(capabilities.at("languages").at("cpp2") == "lexical-layout");
    const auto& features = capabilities.at("frontendFeatures").at("cpp2");
    require(std::find(features.begin(), features.end(), "parameter-passing-modes") != features.end());
    require(std::find(features.begin(), features.end(), "pre-post-contract-layout") != features.end());
    require(capabilities.at("semanticParser") == false);
}
void basic_layout() {
    equals("int main(){int x=1;return x;}", Language::cpp,
           "int main() {\n    int x = 1;\n    return x;\n}\n");
    equals("int f(int x){if(x){x++;}else{x--;}return x;}", Language::c,
           "int f(int x) {\n    if (x) {\n        x++;\n    } else {\n        x--;\n    }\n    return x;\n}\n");
    equals("answer:(x:int)->int={return x+1;}", Language::cpp2,
           "answer: (x: int) -> int = {\n    return x + 1;\n}\n");
    equals("std::vector<int> values;", Language::cpp, "std::vector<int> values;\n");
    equals("for(int i=0;i<3;++i){f(i);}", Language::cpp,
           "for (int i = 0; i < 3; ++i) {\n    f(i);\n}\n");
}
void opaque_spelling() {
    const std::string directive = "#define VALUE(x) ((x) + 1)\\\n + 0\n";
    const auto result = cx::fmt::format(directive + "int f(){return VALUE(  2,3 );}", Language::cpp);
    require(result.ok && result.text.starts_with(directive));
    require(result.text.find("VALUE(  2,3 )") != std::string::npos);
    const std::string literal = "u8R\"tag(first {\n  second \\\"\n)tag\"_suffix";
    const auto raw = cx::fmt::format("auto s=" + literal + ";", Language::cpp);
    require(raw.ok && raw.text.find(literal) != std::string::npos);
    equals("auto n=1'000;auto x=0x1.fp+2;", Language::cpp,
           "auto n = 1'000;\nauto x = 0x1.fp+2;\n");
    const std::string comments = "/* heading {\n    spelling  } */";
    const auto comment = cx::fmt::format(comments + "\nint x=1;//keep  spacing", Language::cpp);
    require(comment.ok && comment.text.starts_with(comments));
    require(comment.text.find("//keep  spacing") != std::string::npos);
    const std::string disabled = "// cxfmt: off\nint    untouched= 1;\n// cxfmt: on\n";
    const auto off = cx::fmt::format(disabled + "int x=2;", Language::cpp);
    require(off.ok && off.text.starts_with(disabled) && off.text.ends_with("int x = 2;\n"));
    const auto operators = cx::fmt::format("int x=a + ++b; int y=a / *p;", Language::cpp);
    require(operators.ok && operators.text.find("+ ++") != std::string::npos && operators.text.find("/ *") != std::string::npos);
}
void toml_layout() {
    equals("name=\"CX\"#keep\n[ owner ]\nactive=true\n", Language::toml,
           "name = \"CX\"  #keep\n[owner]\nactive = true\n");
    equals("values=[1,2,3]\ninline={x=1,y=2}\n", Language::toml,
           "values = [1, 2, 3]\ninline = { x = 1, y = 2 }\n");
    const std::string literal = "'''first\n   literal indentation \nlast'''";
    const auto result = cx::fmt::format("description=" + literal + "\nother=1\n", Language::toml);
    require(result.ok && result.text.find(literal) != std::string::npos);
    equals("array=[\n1,\n2,\n]\n", Language::toml, "array = [\n    1,\n    2,\n]\n");
    equals("stamp=1979-05-27 07:32:00Z\nhex=0xDEAD_BEEF\n", Language::toml,
           "stamp = 1979-05-27 07:32:00Z\nhex = 0xDEAD_BEEF\n");
}
void newline_and_width() {
    equals("int x=1;\r\n", Language::cpp, "int x = 1;\r\n");
    Style lf; lf.newline = Newline::lf;
    equals("int x=1;\r\n", Language::cpp, "int x = 1;\n", lf);
    Style tabs; tabs.use_tabs = true;
    equals("int f(){return 0;}", Language::cpp, "int f() {\n\treturn 0;\n}\n", tabs);
    Style narrow; narrow.column_limit = 20;
    const auto result = cx::fmt::format("f(abcdefghijklmno,second_argument,third_argument);", Language::cpp, narrow);
    require(result.ok && result.text.find(",\n    second_argument") != std::string::npos);
    const auto again = cx::fmt::format(result.text, Language::cpp, narrow);
    require(again.ok && again.edits.empty());
    Style no_final; no_final.final_newline = false;
    equals("int x=1;\n", Language::cpp, "int x = 1;", no_final);
    equals("\xef\xbb\xbfint x=1;", Language::cpp, "\xef\xbb\xbfint x = 1;\n");
}
void ranges_and_edits() {
    const std::string source = "int a=1;\nint b=2;\n";
    const auto result = cx::fmt::format(source, Language::cpp, {}, ByteRange{9, 17});
    require(result.ok && result.text == "int a=1;\nint b = 2;\n");
    require(result.effective_range && result.effective_range->begin == 9 && result.effective_range->end == source.size());
    for (const auto& edit : result.edits) require(edit.range.begin >= 9 && edit.range.end <= source.size());
    const std::string block = "int f(){\nreturn 1;\n}\n";
    const auto first_line = cx::fmt::format(block, Language::cpp, {}, ByteRange{0, 8});
    require(first_line.ok && first_line.text == "int f() {\nreturn 1;\n}\n");
    std::vector<Edit> insert = {{{1, 1}, "++"}};
    require(apply_edits("ab", insert) == "a++b");
    require(map_offset(1, insert, Bias::left) == 1 && map_offset(1, insert, Bias::right) == 3 && map_offset(2, insert) == 4);
    std::vector<Edit> replace = {{{1, 3}, "X"}};
    require(map_offset(2, replace, Bias::left) == 1 && map_offset(2, replace) == 2 && map_offset(3, replace, Bias::left) == 2);
    bool refused = false;
    try { (void)apply_edits("abcd", {{{2, 4}, "x"}, {{1, 2}, "y"}}); }
    catch (const std::invalid_argument&) { refused = true; }
    require(refused);
    const auto utf8 = cx::fmt::format("// \xe4\xb8\xad\nint x=1;", Language::cpp, {}, ByteRange{4, 5});
    require(!utf8.ok && utf8.diagnostics.front().code == "CXFMT004");
    const auto position = position_at("\xe4\xb8\xad\nxy", 6);
    require(position.line == 2 && position.column == 3);
}
void errors_and_configuration() {
    const auto string = cx::fmt::format("int f(){const char*s=\"open\n}", Language::cpp);
    require(!string.ok && string.edits.empty() && string.diagnostics.front().code == "CXFMT103");
    const auto raw = cx::fmt::format("auto s=R\"tag(unclosed;", Language::cpp);
    require(!raw.ok && raw.diagnostics.front().code == "CXFMT102");
    const auto comment = cx::fmt::format("/* unclosed", Language::c);
    require(!comment.ok && comment.diagnostics.front().code == "CXFMT101");
    const auto delimiter = cx::fmt::format("int f(){", Language::cpp);
    require(!delimiter.ok && delimiter.diagnostics.front().code == "CXFMT104");
    const auto toml = cx::fmt::format("name = [", Language::toml);
    require(!toml.ok && toml.diagnostics.front().code == "CXFMT201");
    const auto nul = cx::fmt::format(std::string("x\0y", 3), Language::cpp);
    require(!nul.ok && nul.diagnostics.front().code == "CXFMT002");
    const auto invalid = cx::fmt::format("\xc0\xaf", Language::cpp);
    require(!invalid.ok && invalid.diagnostics.front().code == "CXFMT002");
    const auto config = parse_config("exclude = ['vendor/**']\ngenerated = true\n[style]\nindent-width = 2\ncolumn-limit = 80\nnewline = 'crlf'\nmacros = ['Declare']\n");
    require(config.ok && config.include_generated && config.style.indent_width == 2 && config.style.column_limit == 80 && config.style.newline == Newline::crlf);
    require(config.style.macros == std::vector<std::string>{"Declare"});
    require(parse_config("[style]\ninclude-order = 'sort'\n").ok);
    require(!parse_config("[style]\nindent-width = 0\n").ok);
    require(!parse_config("[style]\nindent-width = 4\nindentWidth = 2\n").ok);
    require(!parse_config("unknown = 1\n").ok);
    require(matches_path("src/main.cpp", "**/*.cpp"));
    require(matches_path("main.cpp", "**/*.cpp"));
    require(!matches_path("src/nested/main.cpp", "src/*.cpp"));
    require(language_for_path("unit.h2") == Language::cpp2 && language_for_path("unit.C") == Language::cpp && language_for_path("schema.capnp") == Language::capnp);
    const auto diff = unified_diff("int x=1;", "int x = 1;\n", "a.cpp");
    require(diff.starts_with("--- a/a.cpp\n+++ b/a.cpp\n@@ ") && diff.find("\\ No newline at end of file") != std::string::npos);
}
} // namespace
int main() {
    frontend_capability_scope();
    basic_layout(); opaque_spelling(); toml_layout(); newline_and_width(); ranges_and_edits(); errors_and_configuration();
    std::cout << "CXFMT unit source cases completed\n";
}
