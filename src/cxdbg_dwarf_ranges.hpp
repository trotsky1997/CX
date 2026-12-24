// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace cx::debug {

enum class DwarfRangeErrorCode {
    none,
    invalid_address_size,
    truncated_input,
    malformed_entry,
    unsupported_version,
    missing_address_index_resolver,
    address_index_unresolved,
    address_overflow,
    resource_limit
};

enum class DwarfRangeEndian { little, big };
enum class DwarfRangeUnitSource { legacy_debug_ranges, dwarf5_debug_rnglists };

struct DwarfAddressRange {
    std::uint64_t begin = 0;
    std::uint64_t end = 0; // exclusive
};

struct DwarfRangeResult {
    DwarfRangeErrorCode error = DwarfRangeErrorCode::none;
    std::string message;
    std::vector<DwarfAddressRange> ranges;
    explicit operator bool() const noexcept { return error == DwarfRangeErrorCode::none; }
};

// Resolve a DWARF address-table index to its absolute address. The resolver is
// owned by the caller; this decoder never reads .debug_addr or target memory.
using DwarfAddressIndexResolver = std::function<bool(std::uint64_t index, std::uint64_t& address)>;

// Decodes a legacy .debug_ranges list. A pair of all-ones addresses selects a
// new base; (0,0) terminates. Other pairs are offsets from the current base.
DwarfRangeResult parse_dwarf_ranges(const std::vector<std::uint8_t>& section,
                                    std::size_t offset,
                                    std::uint8_t address_size,
                                    DwarfRangeEndian endian,
                                    std::uint64_t initial_base,
                                    std::size_t max_ranges = 1000000);

// Decodes one DWARF5 .debug_rnglists list beginning at offset. Supported
// opcodes are end_of_list, base_address, start_end, start_length,
// offset_pair, base_addressx, startx_endx, and startx_length.
DwarfRangeResult parse_dwarf_rnglists(const std::vector<std::uint8_t>& section,
                                      std::size_t offset,
                                      std::uint8_t address_size,
                                      DwarfRangeEndian endian,
                                      std::uint64_t initial_base,
                                      const DwarfAddressIndexResolver& resolver = {},
                                      std::size_t max_ranges = 1000000);

} // namespace cx::debug
