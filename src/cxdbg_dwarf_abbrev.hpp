// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace cx::debug {

enum class DwarfAbbrevErrorCode {
    none,
    truncated_input,
    malformed_uleb128,
    malformed_sleb128,
    invalid_tag,
    invalid_children,
    invalid_attribute_form,
    resource_limit,
    duplicate_code
};

struct DwarfAbbrevAttribute {
    std::uint64_t name = 0;
    std::uint64_t form = 0;
    // Set only for DW_FORM_implicit_const (0x21).
    bool has_implicit_const = false;
    std::int64_t implicit_const = 0;
};

struct DwarfAbbrevEntry {
    std::uint64_t code = 0;
    std::uint64_t tag = 0;
    bool has_children = false;
    std::vector<DwarfAbbrevAttribute> attributes;
};

struct DwarfAbbrevTable {
    std::size_t offset = 0;
    std::vector<DwarfAbbrevEntry> entries;
};

struct DwarfAbbrevResult {
    DwarfAbbrevErrorCode error = DwarfAbbrevErrorCode::none;
    std::string message;
    std::vector<DwarfAbbrevTable> tables;
    explicit operator bool() const noexcept { return error == DwarfAbbrevErrorCode::none; }
};

// Parses only caller-supplied .debug_abbrev bytes. A table ends at abbreviation
// code zero; the section may contain multiple tables. All ULEB128/SLEB128
// values are bounded to 64 bits. Limits bound table, entry and attribute counts.
DwarfAbbrevResult parse_dwarf_abbrev(const std::vector<std::uint8_t>& section,
                                     std::size_t max_tables = 4096,
                                     std::size_t max_entries = 1000000,
                                     std::size_t max_attributes = 4000000);

} // namespace cx::debug
