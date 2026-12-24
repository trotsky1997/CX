// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cxdbg_dwarf_abbrev.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace cx::debug {

enum class DwarfDieErrorCode {
    none,
    truncated_input,
    malformed_uleb128,
    malformed_sleb128,
    invalid_unit_length,
    unsupported_version,
    malformed_header,
    missing_abbrev_table,
    invalid_abbrev_code,
    unsupported_form,
    invalid_reference,
    unterminated_string,
    resource_limit
};

struct DwarfDieAttribute {
    std::uint64_t name = 0;
    std::uint64_t form = 0;
    std::uint64_t unsigned_value = 0;
    std::int64_t signed_value = 0;
    std::string string_value;
    bool has_unsigned_value = false;
    bool has_signed_value = false;
    bool has_string_value = false;
    // Expression bytes, excluding the encoded length prefix.
    // A present empty expression is distinguished from a non-expression form.
    std::vector<std::uint8_t> expression_bytes;
    bool has_expression_value = false;
};

struct DwarfDie {
    std::uint64_t offset = 0; // Relative to .debug_info.
    std::uint64_t abbreviation_code = 0;
    std::uint64_t tag = 0;
    std::size_t unit_index = 0;
    std::size_t parent_index = static_cast<std::size_t>(-1);
    std::vector<std::size_t> children;
    std::vector<DwarfDieAttribute> attributes;
};

struct DwarfDieUnit {
    std::uint64_t offset = 0; // Relative to .debug_info.
    std::uint64_t end_offset = 0; // Exclusive, relative to .debug_info.
    std::uint64_t abbrev_offset = 0;
    std::uint64_t unit_type = 0; // DWARF5 unit type; zero for versions 2–4.
    std::uint8_t version = 0;
    std::uint8_t offset_size = 0;
    std::uint8_t address_size = 0;
    std::uint64_t first_die = 0;
    std::uint64_t die_count = 0;
};

struct DwarfDieIndexResult {
    DwarfDieErrorCode error = DwarfDieErrorCode::none;
    std::string message;
    std::vector<DwarfDieUnit> units;
    std::vector<DwarfDie> dies;
    explicit operator bool() const noexcept { return error == DwarfDieErrorCode::none; }
};

// Parses caller-supplied .debug_info, .debug_abbrev and optional string sections.
// All offsets in the result are relative to .debug_info.
// Expression limits apply to retained payload bytes per attribute and across
// the entire result. Legacy block forms for location and frame_base are retained
// as expressions as well. Existing callers may omit both expression limits.
// DW_FORM_line_strp requires a nonempty .debug_line_str section.
DwarfDieIndexResult parse_dwarf_die_index(
    const std::vector<std::uint8_t>& debug_info,
    const std::vector<std::uint8_t>& debug_abbrev,
    const std::vector<std::uint8_t>& debug_str = {},
    std::size_t max_units = 4096,
    std::size_t max_dies = 1000000,
    std::size_t max_attributes = 4000000,
    std::size_t max_string_bytes = 1048576,
    std::size_t max_expression_bytes = 1048576,
    std::size_t max_total_expression_bytes = 16777216,
    const std::vector<std::uint8_t>& debug_line_str = {});

} // namespace cx::debug
