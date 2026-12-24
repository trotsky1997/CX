// SPDX-License-Identifier: Apache-2.0
// Source-only unit checks. Compile this file with the production implementation
// and the repository's existing CXDBG line-table implementation in a test
// target; this file intentionally provides no test runner or executable entry.
#include "../src/cxdap_breakpoint_locations.hpp"

#include <cassert>

namespace cx::debug::tests {

void cxdap_breakpoint_locations_source_checks() {
    LineTable table;
    assert(table.add({"owned", 0x10, 4, "src/main.cpp", 2, 1, std::nullopt}));
    assert(table.add({"owned", 0x20, 4, "src/main.cpp", 2, 8, std::nullopt}));
    assert(table.add({"owned", 0x30, 4, "src/main.cpp", 4, 3, std::nullopt}));
    assert(table.add({"owned", 0x40, 4, "src/other.cpp", 2, 2, std::nullopt}));

    const auto whole = dap_breakpoint_locations(table, "src/main.cpp", 1, 3);
    assert(whole.is_array());
    assert(whole.size() == 2);
    assert(whole[0]["line"] == 1 && whole[0]["column"] == 0);
    assert(whole[1]["line"] == 1 && whole[1]["column"] == 7);

    const auto bounded = dap_breakpoint_locations(table, "src/main.cpp", 1, 1, 7, 7);
    assert(bounded.size() == 1);
    assert(bounded[0]["line"] == 1 && bounded[0]["column"] == 7);

    const auto missing_source = dap_breakpoint_locations(table, "src/absent.cpp", 0, 9);
    assert(missing_source.is_array() && missing_source.empty());
    const auto reversed = dap_breakpoint_locations(table, "src/main.cpp", 3, 1);
    assert(reversed.is_array() && reversed.empty());
}

} // namespace cx::debug::tests
