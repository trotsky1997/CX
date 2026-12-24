// SPDX-License-Identifier: Apache-2.0
// Source-only fixture. Compile with cxdbg_dwarf_die_index.cpp and
// cxdbg_dwarf_abbrev.cpp in the repository's normal unit-test target.
#include "../src/cxdbg_dwarf_die_index.hpp"

#include <cassert>
#include <cstdint>
#include <vector>

int main() {
    using namespace cx::debug;
    // One DWARF4 compile unit, one CU DIE with DW_AT_name="x".
    const std::vector<std::uint8_t> abbrev = {
        1, 0x11, 0, 3, 8, 0, 0, 0
    };
    const std::vector<std::uint8_t> info = {
        0x0a,0,0,0, 4,0, 0,0,0,0, 4, 1, 'x', 0
    };
    auto parsed = parse_dwarf_die_index(info, abbrev);
    assert(parsed);
    assert(parsed.units.size() == 1);
    assert(parsed.units[0].version == 4);
    assert(parsed.dies.size() == 1);
    assert(parsed.dies[0].offset==11);
    assert(parsed.dies[0].tag == 0x11);
    assert(parsed.dies[0].attributes.size() == 1);
    assert(parsed.dies[0].attributes[0].has_string_value);
    assert(parsed.dies[0].attributes[0].string_value == "x");

    auto truncated = parse_dwarf_die_index({0x0b, 0, 0}, abbrev);
    assert(!truncated);
    assert(truncated.error == DwarfDieErrorCode::truncated_input);

    // Unknown form is reported explicitly instead of guessing its width.
    const std::vector<std::uint8_t> unknown_abbrev = {1,0x11,0,3,0x77,0,0,0};
    const std::vector<std::uint8_t> unknown_info = {
        0x09,0,0,0, 4,0, 0,0,0,0, 4, 1, 0
    };
    auto unsupported = parse_dwarf_die_index(unknown_info, unknown_abbrev);
    assert(!unsupported);
    assert(unsupported.error == DwarfDieErrorCode::unsupported_form);

    // DWARF5 compile unit with DW_AT_name (strp) and DW_AT_comp_dir (line_strp).
    const std::vector<std::uint8_t> string_abbrev = {
        1,0x11,0, 3,0x0e, 0x1b,0x1f, 0,0, 0
    };
    const std::vector<std::uint8_t> strings = {0,'C','U',0};
    const std::vector<std::uint8_t> line_strings = {0,'d','i','r',0};
    const std::vector<std::uint8_t> info32 = {
        0x11,0,0,0, 5,0, 1,8, 0,0,0,0,
        1, 1,0,0,0, 1,0,0,0
    };
    auto parse_strings = [&](const std::vector<std::uint8_t>& bytes,
                             const std::vector<std::uint8_t>& line,
                             std::size_t limit = 1048576) {
        return parse_dwarf_die_index(bytes, string_abbrev, strings,
                                     4096, 1000000, 4000000, limit,
                                     1048576, 16777216, line);
    };
    auto parsed32 = parse_strings(info32, line_strings);
    assert(parsed32);
    assert(parsed32.units.size() == 1 && parsed32.units[0].version == 5);
    assert(parsed32.units[0].offset_size == 4);
    assert(parsed32.dies.size() == 1 && parsed32.dies[0].attributes.size() == 2);
    const auto& attrs32 = parsed32.dies[0].attributes;
    assert(attrs32[0].form == 0x0e && attrs32[0].has_string_value);
    assert(attrs32[0].string_value == "CU");
    assert(attrs32[1].form == 0x1f && attrs32[1].has_string_value);
    assert(attrs32[1].string_value == "dir");

    // DWARF64 uses eight-byte offsets even with a four-byte address size.
    const std::vector<std::uint8_t> info64 = {
        0xff,0xff,0xff,0xff, 0x1d,0,0,0,0,0,0,0,
        5,0, 1,4, 0,0,0,0,0,0,0,0,
        1, 1,0,0,0,0,0,0,0, 1,0,0,0,0,0,0,0
    };
    auto parsed64 = parse_strings(info64, line_strings);
    assert(parsed64);
    assert(parsed64.units[0].offset_size == 8 && parsed64.units[0].address_size == 4);
    assert(parsed64.dies[0].attributes[0].string_value == "CU");
    assert(parsed64.dies[0].attributes[1].string_value == "dir");

    auto missing = parse_strings(info32, {});
    assert(!missing && missing.error == DwarfDieErrorCode::unsupported_form);
    auto outside = info32;
    outside[17] = 5;
    auto bad_offset = parse_strings(outside, line_strings);
    assert(!bad_offset && bad_offset.error == DwarfDieErrorCode::truncated_input);
    auto unterminated = parse_strings(info32, {0,'d','i','r'});
    assert(!unterminated && unterminated.error == DwarfDieErrorCode::unterminated_string);
    auto too_long = parse_strings(info32, line_strings, 2);
    assert(!too_long && too_long.error == DwarfDieErrorCode::unterminated_string);
    auto at_limit = parse_strings(info32, line_strings, 3);
    assert(at_limit);

    // Shorten the unit itself so bytes beyond its end cannot complete the offset.
    auto short_offset = info32;
    short_offset[0] = 0x10;
    auto truncated_offset = parse_strings(short_offset, line_strings);
    assert(!truncated_offset && truncated_offset.error == DwarfDieErrorCode::truncated_input);

    // Indirect forms resolve to the same string section.
    const std::vector<std::uint8_t> indirect_abbrev = {1,0x11,0, 3,0x16, 0,0,0};
    const std::vector<std::uint8_t> indirect_info = {
        0x0e,0,0,0, 5,0, 1,8, 0,0,0,0, 1, 0x1f, 1,0,0,0
    };
    auto indirect = parse_dwarf_die_index(indirect_info, indirect_abbrev, strings,
                                          4096, 1000000, 4000000, 1048576,
                                          1048576, 16777216, line_strings);
    assert(indirect);
    assert(indirect.dies[0].attributes[0].form == 0x1f);
    assert(indirect.dies[0].attributes[0].string_value == "dir");
}
