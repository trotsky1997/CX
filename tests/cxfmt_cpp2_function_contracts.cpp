// SPDX-License-Identifier: Apache-2.0
#include "cxfmt.hpp"
#include <cassert>
#include <string>

int main() {
    using namespace cx::fmt;
    const std::string input = R"(f : (x : int) -> int pre ( x > 0 ) post<group, flag>(result > x) = {
}
)";
    const auto formatted = format(input, Language::cpp2);
    assert(formatted.ok);
    assert(formatted.text == R"(f: (x: int) -> int pre(x > 0) post<group, flag>(result > x) = {
}
)");
    assert(apply_edits(input, formatted.edits) == formatted.text);
    assert(format(formatted.text, Language::cpp2).text == formatted.text);
    const std::string complex = R"(g: (x: int) -> int pre (check(x), "message") = {
}
)";
    const auto result = format(complex, Language::cpp2);
    assert(result.ok && result.text.find(R"(pre(check(x), "message"))") != std::string::npos);
    const std::string unsupported = "pre( x > 0 );\n";
    assert(format(unsupported, Language::cpp2).text == unsupported);
}
