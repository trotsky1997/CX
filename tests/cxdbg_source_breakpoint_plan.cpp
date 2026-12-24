// SPDX-License-Identifier: Apache-2.0
#include "../src/cxdbg_source_breakpoint_plan.hpp"

#include <cassert>

using namespace cx::debug;

int main() {
    LineTable table;
    assert(table.add({"app", 0x10, 4, "src\\unit.cpp", 8, 1, {}}));
    assert(table.add({"app", 0x20, 4, "src/unit.cpp", 10, 1, {}}));
    assert(table.add({"app", 0x30, 4, "src/unit.cpp", 10, 5, {}}));
    assert(table.add({"other", 0x10, 4, "src/unit.cpp", 10, 1, {}}));

    const auto following = plan_source_breakpoint(table, "src/./unit.cpp", 9);
    assert(following.selected_line == 10);
    assert(following.locations.size() == 2);
    assert(following.ambiguous);
    assert(following.source_path == "src/unit.cpp");

    const auto exact_missing = plan_source_breakpoint(table, "src/unit.cpp", 9, true);
    assert(exact_missing.locations.empty());
    assert(!exact_missing.ambiguous);

    const auto exact_hit = plan_source_breakpoint(table, "src/unit.cpp", 8, true, "app");
    assert(exact_hit.selected_line == 8);
    assert(exact_hit.locations.size() == 1);
    assert(!exact_hit.ambiguous);

    const auto module_filtered = plan_source_breakpoint(table, "src/unit.cpp", 10, true, "other");
    assert(module_filtered.locations.size() == 1);
    assert(!module_filtered.ambiguous);

    const auto absent = plan_source_breakpoint(table, "src/missing.cpp", 1);
    assert(absent.locations.empty());
    assert(absent.source_path.empty());
    return 0;
}
