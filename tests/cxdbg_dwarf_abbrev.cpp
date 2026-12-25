// SPDX-License-Identifier: Apache-2.0
#include "../src/cxdbg_dwarf_abbrev.hpp"

#include <cassert>
#include <cstdint>
#include <vector>

int main() {
    using namespace cx::debug;

    // Two entries: the first has an implicit constant encoded as SLEB128 -3;
    // the second has no attributes. A second empty table follows.
    const std::vector<std::uint8_t> bytes = {
        0x01, 0x11, 0x01, 0x03, 0x21, 0x7d, 0x00, 0x00,
        0x02, 0x2e, 0x00, 0x00, 0x00, 0x00, 0x00
    };
    const DwarfAbbrevResult parsed = parse_dwarf_abbrev(bytes);
    assert(parsed);
    assert(parsed.tables.size() == 2);
    assert(parsed.tables[0].offset == 0);
    assert(parsed.tables[0].entries.size() == 2);
    assert(parsed.tables[0].entries[0].code == 1);
    assert(parsed.tables[0].entries[0].tag == 0x11);
    assert(parsed.tables[0].entries[0].has_children);
    assert(parsed.tables[0].entries[0].attributes.size() == 1);
    assert(parsed.tables[0].entries[0].attributes[0].name == 3);
    assert(parsed.tables[0].entries[0].attributes[0].form == 0x21);
    assert(parsed.tables[0].entries[0].attributes[0].has_implicit_const);
    assert(parsed.tables[0].entries[0].attributes[0].implicit_const == -3);
    assert(parsed.tables[0].entries[1].code == 2);
    assert(!parsed.tables[0].entries[1].has_children);
    assert(parsed.tables[1].offset == 14);
    assert(parsed.tables[1].entries.empty());

    const DwarfAbbrevResult truncated = parse_dwarf_abbrev({0x01, 0x11});
    assert(!truncated);
    assert(truncated.error == DwarfAbbrevErrorCode::truncated_input);
    assert(truncated.tables.empty());

    const DwarfAbbrevResult malformed = parse_dwarf_abbrev({0x01, 0x11, 0x02});
    assert(!malformed);
    assert(malformed.error == DwarfAbbrevErrorCode::invalid_children);

    const auto duplicate = parse_dwarf_abbrev({
        1, 0x11, 0, 0, 0, 2, 0x2e, 0, 0, 0, 1, 0x34, 0, 0, 0, 0});
    assert(!duplicate && duplicate.error == DwarfAbbrevErrorCode::duplicate_code);
    assert(duplicate.tables.empty());

    const auto separate = parse_dwarf_abbrev({
        1, 0x11, 0, 0, 0, 0, 1, 0x34, 0, 0, 0, 0});
    assert(separate && separate.tables.size() == 2);
    assert(separate.tables[0].entries[0].tag == 0x11);
    assert(separate.tables[1].entries[0].tag == 0x34);

    const DwarfAbbrevResult limited = parse_dwarf_abbrev({0x00, 0x00}, 1, 100, 100);
    assert(!limited);
    assert(limited.error == DwarfAbbrevErrorCode::resource_limit);
}
