// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_internal.hpp"

#include <cassert>
#include <string>
#include <string_view>

namespace {
std::string render(std::string_view source, const cx::fmt::Style& style = {}) {
    const auto layout = cx::fmt::detail::layout_capnp(source, style, "\n");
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
    using namespace cx::fmt;
    const std::string source = "@0xbadf00d; # schema id\nstruct  Person{ name @0 :Text; age@1:Int32=42; union{ email @2 :Text; phone @3 :Text; } }\n";
    const std::string formatted = render(source);
    assert(formatted.find("@0xbadf00d;") != std::string::npos);
    assert(formatted.find("name @0 :Text;") != std::string::npos);
    assert(formatted.find("union {") != std::string::npos);
    assert(formatted.find("# schema id") != std::string::npos);
    assert(render(formatted) == formatted);

    const std::string literals = "const text :Text = \"a\\\" # still text\"; # real comment\nconst bytes :Data = 'x\\\\y';\n";
    const std::string literal_result = render(literals);
    assert(literal_result.find("\"a\\\" # still text\"") != std::string::npos);
    assert(literal_result.find("'x\\\\y'") != std::string::npos);
    assert(literal_result.find("# real comment") != std::string::npos);

    const std::string nested = "struct X{values @0 :List(List(Int32))=[]; flags @1 :List(Bool)=[true,false];}\n";
    const std::string nested_result = render(nested);
    assert(nested_result.find("List(List(Int32))") != std::string::npos);
    assert(nested_result.find("=[true, false]") != std::string::npos);

    const auto bad = detail::layout_capnp("const x :Text = \"broken\n", Style{}, "\n");
    assert(!bad.document.diagnostics.empty());
    assert(bad.document.diagnostics.front().code == "capnp.unterminated-string");
    const auto imbalance = detail::layout_capnp("struct X { field @0 :Text;\n", Style{}, "\n");
    assert(!imbalance.document.diagnostics.empty());

    Style crlf;
    crlf.newline = Newline::crlf;
    const auto windows = render("struct X{value @0 :Int32;}\n", crlf);
    assert(windows.find("\r\n") != std::string::npos);
}
