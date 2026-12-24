// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

namespace cx::debug {

enum class DwarfStringOffsetsEndian { little, big };

enum class DwarfStringOffsetsErrorCode {
    none,
    truncated_input,
    invalid_unit_length,
    unsupported_version,
    malformed_header,
    invalid_base,
    index_out_of_range,
    string_offset_out_of_range,
    unterminated_string,
    resource_limit
};

struct DwarfStringOffsetsContribution {
    std::uint64_t header_offset = 0;
    std::uint64_t entries_offset = 0;
    std::uint64_t end_offset = 0; // exclusive
    std::uint64_t entry_count = 0;
    std::uint8_t offset_size = 0; // 4 for DWARF32, 8 for DWARF64
};

struct DwarfStringOffsetsResult {
    DwarfStringOffsetsErrorCode error = DwarfStringOffsetsErrorCode::none;
    std::string message;
    DwarfStringOffsetsContribution contribution;
    std::uint64_t string_offset = 0;
    std::string value; // owns the bytes of the resolved string, excluding NUL
    explicit operator bool() const noexcept {
        return error == DwarfStringOffsetsErrorCode::none;
    }
};

// Read a DWARF5 contribution at its initial-length field. All offsets are
// relative to the start of the supplied .debug_str_offsets section.
DwarfStringOffsetsResult parse_dwarf_string_offsets_contribution(
    std::span<const std::byte> section, std::uint64_t header_offset,
    DwarfStringOffsetsEndian endian);

// Resolve an index using DW_AT_str_offsets_base, which points to the first
// entry of a contribution. String offsets are relative to .debug_str.
// max_string_bytes excludes the terminating NUL. max_contributions bounds
// the scan from the start of the offsets section to locate the base.
// Both sections must remain valid and unchanged during the call.
DwarfStringOffsetsResult resolve_dwarf_string_offset(
    std::span<const std::byte> offsets_section,
    std::span<const std::byte> string_section,
    std::uint64_t base, std::uint64_t index, DwarfStringOffsetsEndian endian,
    std::size_t max_string_bytes = 1048576,
    std::size_t max_contributions = 4096);

} // namespace cx::debug
