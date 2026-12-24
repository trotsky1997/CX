// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace cx::debug {

enum class DwarfAddressTableErrorCode {
    none,
    invalid_address_size,
    truncated_input,
    invalid_unit_length,
    unsupported_version,
    unsupported_segment_selector_size,
    address_size_mismatch,
    index_out_of_range,
    address_overflow,
    resource_limit
};

enum class DwarfAddressTableEndian { little, big };

struct DwarfAddressTableResult {
    DwarfAddressTableErrorCode error = DwarfAddressTableErrorCode::none;
    std::string message;
    std::uint64_t contribution_base = 0; // Offset of entry zero in the supplied section.
    std::uint8_t address_size = 0;
    std::uint8_t segment_selector_size = 0;
    std::uint64_t entry_count = 0;
    std::uint64_t end_offset=0;
    explicit operator bool() const noexcept { return error == DwarfAddressTableErrorCode::none; }
};

struct DwarfAddressResult {
    DwarfAddressTableErrorCode error = DwarfAddressTableErrorCode::none;
    std::string message;
    std::uint64_t address = 0;
    explicit operator bool() const noexcept { return error == DwarfAddressTableErrorCode::none; }
};

// Parses one DWARF5 .debug_addr contribution from caller-supplied bounded bytes.
// DWARF32 and DWARF64 initial lengths are supported. A nonzero segment-selector
// size is reported explicitly as unsupported. The returned contribution_base
// points at the first address entry (the base used by DW_AT_addr_base).
DwarfAddressTableResult parse_dwarf_address_table(
    const std::vector<std::uint8_t>& section,
    std::size_t contribution_offset,
    DwarfAddressTableEndian endian,
    std::size_t max_entries = 1000000);

// Resolves index relative to contribution_base. The contribution header is
// checked again, so callers cannot accidentally index a different contribution
// by passing an unrelated base. expected_address_size must be 1, 2, 4, or 8.
DwarfAddressResult resolve_dwarf_address_index(
    const std::vector<std::uint8_t>& section,
    std::uint64_t contribution_base,
    std::uint64_t index,
    std::uint8_t expected_address_size,
    DwarfAddressTableEndian endian);

} // namespace cx::debug
