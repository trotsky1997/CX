// SPDX-License-Identifier: Apache-2.0
#include "../src/cxdbg_line_table.hpp"

#include <cassert>
#include <string>
#include <vector>

using cx::debug::LineQuery;
using cx::debug::LineRecord;
using cx::debug::LineTable;

int main() {
    LineTable table;
    std::string error;
    assert(table.add({"app", 100, 8, "src/main.cpp", 12, 3, std::nullopt}, &error));
    assert(table.add({"app", 108, 4, "src/main.cpp", 13, 1, 1}, &error));
    assert(table.add({"lib", 100, 8, "src/main.cpp", 12, 3, std::nullopt}, &error));

    auto at_start = table.offset_to_line("app", 100);
    auto at_last_byte = table.offset_to_line("app", 107);
    auto at_end = table.offset_to_line("app", 108);
    assert(at_start && at_start->line == 12 && at_start->column == 3);
    assert(at_last_byte && at_last_byte->line == 12);
    assert(at_end && at_end->line == 13 && at_end->inline_depth == 1);
    assert(!table.offset_to_line("app", 112));

    assert(table.add({"app", 100, 8, "src/main.cpp", 12, 3, std::nullopt}, &error));
    assert(table.size() == 3); // duplicate accepted idempotently
    assert(!table.add({"app", 104, 2, "src/other.cpp", 2, 1, std::nullopt}, &error));
    assert(error == "overlapping records in module");

    auto matches = table.line_to_offsets({"app", "src/main.cpp", 12, std::nullopt});
    assert(matches.size() == 1 && matches[0].section_offset == 100);
    auto column_matches = table.line_to_offsets({"app", "src/main.cpp", 12, 2});
    assert(column_matches.empty());

    auto mapped = table.line_to_offsets({"app", "generated.cpp", 40, 1},
        [](const LineQuery& input) -> std::optional<LineQuery> {
            if (input.source_path != "generated.cpp" || input.line != 40) return std::nullopt;
            return LineQuery{"app", "src/main.cpp", 12, 3};
        });
    assert(mapped.size() == 1 && mapped[0].section_offset == 100);
    auto unmapped = table.line_to_offsets({"app", "generated.cpp", 41, std::nullopt},
        [](const LineQuery&) -> std::optional<LineQuery> { return std::nullopt; });
    assert(unmapped.empty());

    table.unload_module("app");
    assert(table.size() == 1);
    assert(!table.offset_to_line("app", 100));
    assert(table.offset_to_line("lib", 100));
    table.clear();
    assert(table.size() == 0);
}
