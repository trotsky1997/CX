// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_dwarf_abbrev.hpp"

#include <limits>
#include <unordered_set>

namespace cx::debug {
namespace {

constexpr std::uint64_t kDwFormImplicitConst = 0x21;

enum class ReadStatus { ok, truncated, malformed };

ReadStatus read_uleb(const std::vector<std::uint8_t>& bytes, std::size_t& pos,
                     std::uint64_t& value) {
    value = 0;
    unsigned shift = 0;
    for (unsigned i = 0; i < 10; ++i) {
        if (pos >= bytes.size()) return ReadStatus::truncated;
        const std::uint8_t byte = bytes[pos++];
        const std::uint8_t payload = byte & 0x7f;
        if (shift == 63 && payload > 1) return ReadStatus::malformed;
        value |= static_cast<std::uint64_t>(payload) << shift;
        if ((byte & 0x80) == 0) return ReadStatus::ok;
        if (i == 9) return ReadStatus::malformed;
        shift += 7;
    }
    return ReadStatus::malformed;
}

ReadStatus read_sleb(const std::vector<std::uint8_t>& bytes, std::size_t& pos,
                     std::int64_t& value) {
    std::uint64_t bits = 0;
    unsigned shift = 0;
    for (unsigned i = 0; i < 10; ++i) {
        if (pos >= bytes.size()) return ReadStatus::truncated;
        const std::uint8_t byte = bytes[pos++];
        const std::uint8_t payload = byte & 0x7f;
        if (shift == 63) {
            // In the tenth byte only the sign bit may be set, and it must
            // agree with the sign extension of the low 63 bits.
            if (payload != 0x00 && payload != 0x7f) return ReadStatus::malformed;
            if (payload == 0x7f) bits |= (std::uint64_t{1} << 63);
        } else {
            bits |= static_cast<std::uint64_t>(payload) << shift;
        }
        shift += 7;
        if ((byte & 0x80) == 0) {
            if (shift < 64 && (byte & 0x40)) bits |= (~std::uint64_t{0}) << shift;
            value = static_cast<std::int64_t>(bits);
            return ReadStatus::ok;
        }
        if (i == 9) return ReadStatus::malformed;
    }
    return ReadStatus::malformed;
}

DwarfAbbrevResult failure(DwarfAbbrevErrorCode code, const char* message) {
    DwarfAbbrevResult result;
    result.error = code;
    result.message = message;
    return result;
}

} // namespace

DwarfAbbrevResult parse_dwarf_abbrev(const std::vector<std::uint8_t>& section,
                                     std::size_t max_tables,
                                     std::size_t max_entries,
                                     std::size_t max_attributes) {
    DwarfAbbrevResult result;
    std::size_t pos = 0;
    std::size_t entry_count = 0;
    std::size_t attribute_count = 0;

    while (pos < section.size()) {
        if (result.tables.size() >= max_tables)
            return failure(DwarfAbbrevErrorCode::resource_limit, "abbreviation table limit exceeded");
        DwarfAbbrevTable table;
        table.offset = pos;
        bool terminated = false;
        std::unordered_set<std::uint64_t> codes;

        while (pos < section.size()) {
            std::uint64_t code = 0;
            ReadStatus status = read_uleb(section, pos, code);
            if (status == ReadStatus::truncated)
                return failure(DwarfAbbrevErrorCode::truncated_input, "truncated abbreviation code");
            if (status == ReadStatus::malformed)
                return failure(DwarfAbbrevErrorCode::malformed_uleb128, "malformed abbreviation code ULEB128");
            if (code == 0) {
                terminated = true;
                break;
            }
            if (entry_count >= max_entries)
                return failure(DwarfAbbrevErrorCode::resource_limit, "abbreviation entry limit exceeded");

            if (!codes.insert(code).second)
                return failure(DwarfAbbrevErrorCode::duplicate_code, "duplicate abbreviation code within table");

            DwarfAbbrevEntry entry;
            entry.code = code;
            status = read_uleb(section, pos, entry.tag);
            if (status == ReadStatus::truncated)
                return failure(DwarfAbbrevErrorCode::truncated_input, "truncated abbreviation tag");
            if (status == ReadStatus::malformed)
                return failure(DwarfAbbrevErrorCode::malformed_uleb128, "malformed abbreviation tag ULEB128");
            if (entry.tag == 0)
                return failure(DwarfAbbrevErrorCode::invalid_tag, "abbreviation tag must be nonzero");
            if (pos >= section.size())
                return failure(DwarfAbbrevErrorCode::truncated_input, "truncated children flag");
            const std::uint8_t children = section[pos++];
            if (children > 1)
                return failure(DwarfAbbrevErrorCode::invalid_children, "children flag must be zero or one");
            entry.has_children = children == 1;

            bool attributes_terminated = false;
            for (;;) {
                std::uint64_t name = 0, form = 0;
                status = read_uleb(section, pos, name);
                if (status == ReadStatus::truncated)
                    return failure(DwarfAbbrevErrorCode::truncated_input, "truncated attribute name");
                if (status == ReadStatus::malformed)
                    return failure(DwarfAbbrevErrorCode::malformed_uleb128, "malformed attribute name ULEB128");
                status = read_uleb(section, pos, form);
                if (status == ReadStatus::truncated)
                    return failure(DwarfAbbrevErrorCode::truncated_input, "truncated attribute form");
                if (status == ReadStatus::malformed)
                    return failure(DwarfAbbrevErrorCode::malformed_uleb128, "malformed attribute form ULEB128");
                if (name == 0 && form == 0) {
                    attributes_terminated = true;
                    break;
                }
                if (name == 0 || form == 0)
                    return failure(DwarfAbbrevErrorCode::invalid_attribute_form, "attribute terminator must be the pair (0, 0)");
                if (attribute_count >= max_attributes)
                    return failure(DwarfAbbrevErrorCode::resource_limit, "abbreviation attribute limit exceeded");
                DwarfAbbrevAttribute attribute;
                attribute.name = name;
                attribute.form = form;
                if (form == kDwFormImplicitConst) {
                    status = read_sleb(section, pos, attribute.implicit_const);
                    if (status == ReadStatus::truncated)
                        return failure(DwarfAbbrevErrorCode::truncated_input, "truncated implicit constant SLEB128");
                    if (status == ReadStatus::malformed)
                        return failure(DwarfAbbrevErrorCode::malformed_sleb128, "malformed implicit constant SLEB128");
                    attribute.has_implicit_const = true;
                }
                entry.attributes.push_back(attribute);
                ++attribute_count;
            }
            if (!attributes_terminated)
                return failure(DwarfAbbrevErrorCode::truncated_input, "unterminated attribute list");
            table.entries.push_back(std::move(entry));
            ++entry_count;
        }
        if (!terminated)
            return failure(DwarfAbbrevErrorCode::truncated_input, "unterminated abbreviation table");
        result.tables.push_back(std::move(table));
    }
    return result;
}

} // namespace cx::debug
