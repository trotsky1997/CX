// SPDX-License-Identifier: Apache-2.0
#include "../src/cxfmt_module_imports.hpp"
#include <cassert>
#include <string>

using namespace cx::fmt;
using namespace cx::fmt::detail;

namespace {
std::string render(std::string source, Newline requested = Newline::lf) {
    Style style;
    style.newline = requested;
    const std::string_view eol = requested == Newline::crlf ? "\r\n" : "\n";
    auto layout = layout_cpp(source, Language::cpp, style, eol);
    format_module_import_gaps(layout, source, style, eol);
    std::string result;
    for (std::size_t i = 0; i < layout.document.tokens.size(); ++i) {
        result += layout.gaps[i];
        result += layout.document.tokens[i].text;
    }
    result += layout.gaps.back();
    return result;
}
}

int main() {
    {
        const std::string input = "module;\n#include <base>\nexport module app;\nimport :core;\nimport <vector>;\n";
        const auto output = render(input);
        assert(output.find("export module app;\n\nimport :core;") != std::string::npos);
        assert(output.find("import :core;\nimport <vector>;") != std::string::npos);
        assert(output.find("import <vector>;") != std::string::npos);
        assert(output.find("import :core;") < output.find("import <vector>;"));
    }
    {
        const std::string input = "export module app;\nexport import net;\nimport :detail;\n";
        const auto output = render(input, Newline::crlf);
        assert(output.find("export module app;\r\n\r\nexport import net;") != std::string::npos);
        assert(output.find("export import net;\r\nimport :detail;") != std::string::npos);
    }
    {
        const std::string input = "export module app;\n// keep this note\nimport :part;\n#define NEXT 1\nimport <local>;\n";
        const auto output = render(input);
        assert(output.find("// keep this note\nimport :part;") != std::string::npos);
        assert(output.find("#define NEXT 1") != std::string::npos);
        assert(output.find("#define NEXT 1\nimport <local>;") != std::string::npos);
    }
    {
        const std::string input = "int module = 0;\nint import = module;\n";
        const auto output = render(input);
        assert(output.find("int module = 0;") != std::string::npos);
        assert(output.find("int import = module;") != std::string::npos);
    }
    {
        const std::string input = "import <my  headers/file.h>;\nimport <normal/file.h>;\n";
        const auto output = render(input);
        assert(output.find("import <my  headers/file.h>;") != std::string::npos);
        assert(output.find("import <normal/file.h>;") != std::string::npos);
        assert(render(output) == output);
        const std::string quoted = "import \"my  headers/file.h\";\n";
        assert(render(quoted).find(quoted) != std::string::npos);
    }

}
