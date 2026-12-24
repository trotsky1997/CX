// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace cx::debug {

enum class DwarfLineErrorCode {
    none,
    invalid_address_size,
    truncated_input,
    invalid_unit_length,
    unsupported_version,
    malformed_program,
    resource_limit
};

struct DwarfLineRange {
    std::uint64_t begin = 0;
    std::uint64_t end = 0; // exclusive
    std::string source_path;
    std::uint32_t line = 0;
    std::uint32_t column = 0;
    std::uint64_t unit_offset = 0; // Relative to .debug_line.
};

struct DwarfLineResult {
    DwarfLineErrorCode error = DwarfLineErrorCode::none;
    std::string message;
    std::vector<DwarfLineRange> ranges;
    explicit operator bool() const noexcept { return error == DwarfLineErrorCode::none; }
};

// Parses only the caller-supplied .debug_line bytes. No target access occurs.
// Units use DWARF32 lengths. Versions 2–4 use the supplied address size;
// version 5 carries the address size and can refer to the supplied string sections.
DwarfLineResult parse_dwarf_line(const std::vector<std::uint8_t>& section,
                                 std::uint8_t address_size,
                                 std::size_t max_units = 4096,
                                 std::size_t max_ranges = 1000000,
                                 std::span<const std::uint8_t> line_strings = {},
                                 std::span<const std::uint8_t> debug_strings = {});

} // namespace cx::debug
