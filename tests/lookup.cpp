// SPDX-License-Identifier: Apache-2.0
#include "lookup.hpp"
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>
using cx::lookup::Scope;
using Names = std::vector<std::string>;
size_t checked = 0;
void expect(std::string_view text, Scope scope, Names wanted = {}) {
    Names names;
    auto observed = cx::lookup::queries(text, names);
    if (observed != scope || (scope == Scope::names && names != wanted)) {
        std::cerr << "unexpected lookup decision " << static_cast<int>(observed) << " for " << text
                  << '\n';
        std::exit(1);
    }
    ++checked;
}
int main(int argc, char **argv) {
    if (argc > 1) {
        for (int i = 1; i < argc; i++) {
            Names names;
            std::ifstream input(argv[i], std::ios::binary);
            if (!input)
                return 2;
            std::string bytes{std::istreambuf_iterator<char>{input}, {}};
            auto scope = cx::lookup::queries(bytes, names);
            if (scope != Scope::names)
                std::cout << static_cast<int>(scope) << ' ' << argv[i] << '\n';
        }
        return 0;
    }
    expect("int main(){}", Scope::names);
    expect("struct S { int Ident__has_embed; int __has_include_suffix; };", Scope::names);
    expect("if (test__has_include(abc) || __has_includex(abc)) {}", Scope::names);
    expect("/* __has_include argument */\n#ifdef __has_include\n#if __has_include (\"q/x.h\")",
           Scope::names, {"q/x.h"});
    expect("/* __has_include\n argument */\n#if __has_include /* nested? */ ( /*text*/ <y>)",
           Scope::names, {"y"});
    expect("// __has_embed (foo)\r\n// __has_include(argument)\n", Scope::names);
    expect("#if __has_include_next(<next.hpp>)", Scope::names, {"next.hpp"});
    expect("#if __has_include(<foo>) || __has_include(\"bar.h\")", Scope::names, {"foo", "bar.h"});
    expect("#if __has_include(\"__has_include\")", Scope::names, {"__has_include"});
    expect("#if __has_\\\ninclude(\"split.h\")", Scope::names, {"split.h"});
    expect("#if __has_\\  \r\ninclude(\"crlf.h\")", Scope::names, {"crlf.h"});
    expect("/\\\n/ __has_include(foo)\n#if __has_include (\"ok\")", Scope::names, {"ok"});
    expect("// continued\\\n__has_include(foo)\n", Scope::names);
    expect("const char*q=\"/*\";\n#if __has_include(\"real\")", Scope::names, {"real"});
    expect("const char*q=\"\\\"__has_include(bad)\";\n#if __has_include(<real>)", Scope::names,
           {"real"});
    expect(R"test(const auto*q=R"tag(/* // __has_include(H) ")tag";
#if __has_include("real")
)test",
           Scope::names, {"real"});
    expect("const int x=1'000;\n#if __has_include(<a>)\n", Scope::names, {"a"});
    expect("struct __has_##name;", Scope::names);
    expect("#define TRAIT(N) \\\n template<class T> \\\n struct __has_##N { }", Scope::names);
    expect("unstruct __has_##name", Scope::tree);
    expect("#define TEST(h) __has_include(h)", Scope::tree);
    expect("#if __has_include /* test */ (MACRO)", Scope::tree);
    expect("#if __has_include (\"broken)", Scope::tree);
    expect("#define OP __has_##x", Scope::tree);
    expect("#define OP __##has_include", Scope::tree);
    expect("#define OP x %:%: include", Scope::tree);
    expect("#if __has_embed(\"image\")", Scope::volatile_input);
    expect("#if __has_embed(X)", Scope::volatile_input);
    expect("#ifdef __has_embed\n", Scope::names);
    std::cout << checked << " lookup lexer checks passed\n";
}
