// SPDX-License-Identifier: Apache-2.0
#include "../src/cxfmt_cpp29_requires_groups.hpp"
#include <cassert>
#include <string>

using namespace cx::fmt;
using namespace cx::fmt::detail;

// Exercise the same token-to-gap interface used by the C++ layout pipeline.
static std::string format_groups(const std::string& source, const Style& style = {},
                                 std::string_view newline = "\n") {
    Layout l;
    l.document = lex_cpp(source, style);
    std::size_t pos = 0;
    for (const auto& token : l.document.tokens) {
        l.gaps.push_back(source.substr(pos, token.begin - pos));
        pos = token.end;
    }
    l.gaps.push_back(source.substr(pos));
    layout_cpp29_requires_groups(l, source, style, newline);
    std::string result;
    for (std::size_t i = 0; i < l.document.tokens.size(); ++i) {
        result += l.gaps[i];
        result += l.document.tokens[i].text;
    }
    return result + l.gaps.back();
}

static void concept_declaration() {
    const std::string input = "template <class T> concept Addable = requires(T a, T b) { a + b; };\n";
    const std::string expected = "template <class T> concept Addable = requires (T a, T b) {\n    a + b;\n};\n";
    assert(format_groups(input) == expected);
    assert(format_groups(expected) == expected);
}

static void nested_requirement() {
    const std::string input = "template <class T> concept Sized = requires(T t) { typename T::value_type; { t.size() } noexcept -> std::same_as<int>; requires sizeof(T) > 1; };\n";
    const std::string expected = "template <class T> concept Sized = requires (T t) {\n    typename T::value_type;\n    { t.size() } noexcept -> std::same_as<int>;\n    requires sizeof(T) > 1;\n};\n";
    assert(format_groups(input) == expected);
    assert(format_groups(expected) == expected);
}

static void inline_lambda() {
    const std::string input = "auto f = []<class T>(T x) requires Small<T> { return requires(T y) { y.run(); }; };\n";
    auto out = format_groups(input);
    assert(out.find("requires Small<T>") != std::string::npos);
    assert(out.find("return requires (T y) {\n") != std::string::npos);
    assert(out.find("y.run();\n") != std::string::npos);
    assert(format_groups(out) == out);
}

static void preservation_and_style() {
    Style s;
    s.indent_width = 2;
    const std::string input = "#define CHECK(x) requires(x) { x; }\n"
        "auto text = R\"tag(requires(T t) { t; })tag\";\n"
        "CHECK(requires(T t) { t; });\n"
        "template <class T> concept C = requires { /* keep */ typename T::type; };\n";
    auto out = format_groups(input, s, "\r\n");
    assert(out.find("#define CHECK(x) requires(x) { x; }\n") != std::string::npos);
    assert(out.find("R\"tag(requires(T t) { t; })tag\"") != std::string::npos);
    assert(out.find("CHECK(requires(T t) { t; });") != std::string::npos);
    assert(out.find("/* keep */ typename T::type;\r\n}") != std::string::npos);
    auto crlf = format_groups("auto x = requires { f(); g(); };", s, "\r\n");
    assert(crlf.find("{\r\n  f();\r\n  g();\r\n}") != std::string::npos);
    s.break_blocks = false;
    auto compact = format_groups("auto x = requires { f(); g(); };", s);
    assert(compact.find("{ f(); g(); }") != std::string::npos);
}

static void trailing_constraint() {
    const std::string input = "template <class T> void f(T t) requires (sizeof(T) > 1) { return; }\n";
    auto out = format_groups(input);
    assert(out.find("\n    requires (sizeof(T) > 1) { return; }") != std::string::npos);
}

int main() {
    concept_declaration();
    nested_requirement();
    inline_lambda();
    preservation_and_style();
    trailing_constraint();
    const auto native = format("template<class T> concept C=requires(T t){t.run();};\n", Language::cpp);
    assert(native.ok && native.text.find("requires (T t) {\n") != std::string::npos);
    assert(native.text.find("t.run();\n") != std::string::npos);
}
