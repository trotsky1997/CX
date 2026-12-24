// SPDX-License-Identifier: Apache-2.0
#include "../src/cxdbg_dwarf_address_table.hpp"

#include <cassert>
#include <cstdint>
#include <vector>

using namespace cx::debug;

namespace {

std::vector<std::uint8_t> little_endian_contribution() {
    // DWARF32: length of the following 4-byte header plus two 4-byte entries.
    return {12, 0, 0, 0, 5, 0, 4, 0, 0x34, 0x12, 0, 0, 0xef, 0xcd, 0xab, 0x89};
}

} // namespace

int main() {
    auto bytes = little_endian_contribution();
    auto parsed = parse_dwarf_address_table(bytes, 0, DwarfAddressTableEndian::little);
    assert(parsed);
    assert(parsed.address_size == 4);
    assert(parsed.segment_selector_size == 0);
    assert(parsed.contribution_base == 8);
    assert(parsed.entry_count == 2);

    auto first = resolve_dwarf_address_index(bytes, parsed.contribution_base, 0, 4,
                                             DwarfAddressTableEndian::little);
    auto second = resolve_dwarf_address_index(bytes, parsed.contribution_base, 1, 4,
                                              DwarfAddressTableEndian::little);
    assert(first && first.address == 0x1234);
    assert(second && second.address == 0x89abcdef);

    auto out_of_range = resolve_dwarf_address_index(bytes, parsed.contribution_base, 2, 4,
                                                    DwarfAddressTableEndian::little);
    assert(!out_of_range && out_of_range.error == DwarfAddressTableErrorCode::index_out_of_range);

    auto wrong_size = resolve_dwarf_address_index(bytes, parsed.contribution_base, 0, 8,
                                                  DwarfAddressTableEndian::little);
    assert(!wrong_size && wrong_size.error == DwarfAddressTableErrorCode::address_size_mismatch);

    auto truncated = bytes;
    truncated.pop_back();
    auto truncated_result = parse_dwarf_address_table(truncated, 0, DwarfAddressTableEndian::little);
    assert(!truncated_result && truncated_result.error == DwarfAddressTableErrorCode::truncated_input);

    auto segmented = bytes;
    segmented[7] = 1;
    auto segmented_result = parse_dwarf_address_table(segmented, 0, DwarfAddressTableEndian::little);
    assert(!segmented_result && segmented_result.error == DwarfAddressTableErrorCode::unsupported_segment_selector_size);

    const std::vector<std::uint8_t> big_endian = {
        0, 0, 0, 12, 0, 5, 4, 0, 0x12, 0x34, 0, 0, 0x89, 0xab, 0xcd, 0xef
    };
    auto big = parse_dwarf_address_table(big_endian, 0, DwarfAddressTableEndian::big);
    assert(big);
    auto big_entry = resolve_dwarf_address_index(big_endian, big.contribution_base, 1, 4,
                                                 DwarfAddressTableEndian::big);
    assert(big_entry && big_entry.address == 0x89abcdef);
}
