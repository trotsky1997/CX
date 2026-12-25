// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_internal.hpp"
#include <cassert>
#include <string>
int main() {
    using namespace cx::fmt;
    const std::string source = "a\r\nb\rc\n\xe4\xb8\xad" "z";
    const auto check = [&](std::size_t offset, std::size_t line, std::size_t column) {
        const auto point = position_at(source, offset);
        assert(point.line == line && point.column == column);
        const auto diagnostic = detail::diagnostic(source, "fixture", "fixture", offset, offset);
        assert(diagnostic.position.line == line && diagnostic.position.column == column);
    };
    check(0, 1, 1);
    check(1, 1, 2);
    check(2, 1, 2);
    check(3, 2, 1);
    check(5, 3, 1);
    check(7, 4, 1);
    check(10, 4, 2);
    check(11, 4, 3);
    const auto terminal = position_at("x\r", 2);
    assert(terminal.line == 2 && terminal.column == 1);
}
