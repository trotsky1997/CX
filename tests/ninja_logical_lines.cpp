// SPDX-License-Identifier: Apache-2.0
#include "ninja_frontend.hpp"
#include <cassert>
using namespace cx::migration::ninja;
int main() {
    auto lines = logical_lines("rule cc\n  command = cc $\n    -o $out $$\nbuild a: cc\n", "build.ninja");
    assert(lines.size() == 3);
    assert(lines[0].text == "rule cc" && !lines[0].indent && lines[0].at.line == 1);
    assert(lines[1].text == "command = cc -o $out $$" && lines[1].indent &&
           lines[1].at.line == 2 && lines[1].at.column == 3);
    assert(lines[2].text == "build a: cc" && lines[2].at.line == 4);
    lines = logical_lines("# comment $\nvalue = $$\n", "build.ninja");
    assert(lines.size() == 1 && lines[0].text == "value = $$" && lines[0].at.line == 2);
    lines = logical_lines("v = x$\n\n", "build.ninja");
    assert(lines.size() == 1 && lines.front().text == "v = x");
    assert(logical_lines("", "build.ninja").empty());
    for (const std::string malformed : {"v = x$", "v = x$\n", "v = x$\n  y$\n"}) {
        bool rejected = false;
        try { (void)logical_lines(malformed, "build.ninja"); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-syntax");
            assert(e.evidence["diagnostics"][0]["file"] == "build.ninja");
            assert(e.evidence["diagnostics"][0]["line"] == 1);
            assert(e.evidence["diagnostics"][0]["message"] == "unclosed Ninja continuation");
            rejected = true;
        }
        assert(rejected);
    }
}
