// SPDX-License-Identifier: Apache-2.0
#include "../src/cxfmt_cpp2_import_layout.hpp"
#include "../src/cxfmt_cpp2.hpp"

#include <stdexcept>
#include <string>
#include <string_view>

namespace {
std::string render(std::string_view source, const cx::fmt::Style& style = {},
                   std::string_view newline = "\n") {
    cx::fmt::detail::Layout result;
    result.document = cx::fmt::detail::lex_cpp(source, style);
    const auto& tokens = result.document.tokens;
    for (std::size_t i = 0; i <= tokens.size(); ++i) {
        const auto begin = i ? tokens[i - 1].end : 0;
        const auto end = i < tokens.size() ? tokens[i].begin : source.size();
        result.gaps.emplace_back(source.substr(begin, end - begin));
    }
    cx::fmt::detail::format_cpp2_import_gaps(result, style, newline);
    std::string text;
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        text += result.gaps[i];
        text += tokens[i].text;
    }
    text += result.gaps.back();
    return text;
}

void expect(std::string_view actual, std::string_view expected) {
    if (actual != expected)
        throw std::runtime_error("Expected:\n" + std::string(expected) +
                                 "\nActual:\n" + std::string(actual));
}
} // namespace

int main() {
    expect(render(""), "");
    const std::string input =
        "export   module   app . core ;\n"
        "import   std . vector ;\n"
        "export   import   : detail ;\n"
        "import   \"my header.hpp\" ;\n";
    const std::string formatted =
        "export module app.core;\n\n"
        "import std.vector;\n"
        "export import :detail;\n"
        "import \"my header.hpp\";\n";
    expect(render(input), formatted);
    expect(render(formatted), formatted);
    expect(render("module ;\nimport <vector> ;\n"),
           "module;\n\nimport <vector>;\n");
    expect(render("module app : implementation ;\r\nimport : detail ;\r\n", {}, "\r\n"),
           "module app:implementation;\r\n\r\nimport :detail;\r\n");
    expect(render("import <dir / file.hpp> ; // retain   comment\n"),
           "import <dir / file.hpp>; // retain   comment\n");
    expect(render("export {\nimport   app . core ;\n}\n"),
           "export {\nimport app.core;\n}\n");
    const std::string nested = "f: () = {\nimport   x ;\n};\n";
    expect(render(nested), nested);
    const std::string directive = "#define IMPORT(x) import   x ;\nIMPORT(foo)\n";
    expect(render(directive), directive);
    const std::string disabled =
        "// fmt: off\nimport   app . core ;\n// fmt: on\n";
    expect(render(disabled), disabled);
    expect(render("module app;\n// keep group comment\nimport   x ;\n"),
           "module app;\n// keep group comment\nimport x;\n");
    const std::string incomplete = "export import thing . ;\n";
    expect(render(incomplete), incomplete);
    cx::fmt::Style macros;
    macros.macros.push_back("MODULE_NAME");
    const std::string macro = "import   MODULE_NAME ;\n";
    expect(render(macro, macros), macro);
}
