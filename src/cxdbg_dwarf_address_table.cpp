// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_dwarf_address_table.hpp"

#include <limits>

namespace cx::debug {
namespace {

DwarfAddressTableResult table_error(DwarfAddressTableErrorCode code, const char* message) {
    DwarfAddressTableResult result;
    result.error = code;
    result.message = message;
    return result;
}

DwarfAddressResult address_error(DwarfAddressTableErrorCode code, const char* message) {
    DwarfAddressResult result;
    result.error = code;
    result.message = message;
    return result;
}

bool read_uint(const std::vector<std::uint8_t>& bytes, std::size_t offset,
               std::size_t width, DwarfAddressTableEndian endian,
               std::uint64_t& value) {
    if (width > 8 || offset > bytes.size() || width > bytes.size() - offset) return false;
    value = 0;
    if (endian == DwarfAddressTableEndian::little) {
        for (std::size_t i = 0; i < width; ++i)
            value |= static_cast<std::uint64_t>(bytes[offset + i]) << (8 * i);
    } else {
        for (std::size_t i = 0; i < width; ++i)
            value = (value << 8) | bytes[offset + i];
    }
    return true;
}

bool valid_address_size(std::uint8_t size) {
    return size == 1 || size == 2 || size == 4 || size == 8;
}

} // namespace

DwarfAddressTableResult parse_dwarf_address_table(
    const std::vector<std::uint8_t>& section, std::size_t contribution_offset,
    DwarfAddressTableEndian endian, std::size_t max_entries) {
    std::uint64_t initial_length = 0;
    if (!read_uint(section, contribution_offset, 4, endian, initial_length))
        return table_error(DwarfAddressTableErrorCode::truncated_input, "truncated contribution length");

    std::size_t header_after_length = 4;
    std::uint64_t length = initial_length;
    std::uint64_t offset_size = 4;
    if (initial_length == 0xffffffffu) {
        if (!read_uint(section, contribution_offset + 4, 8, endian, length))
            return table_error(DwarfAddressTableErrorCode::truncated_input, "truncated DWARF64 contribution length");
        header_after_length = 12;
        offset_size = 8;
    } else if (initial_length >= 0xfffffff0u) {
        return table_error(DwarfAddressTableErrorCode::invalid_unit_length, "reserved initial length value");
    }

    if (contribution_offset > section.size() || header_after_length > section.size() - contribution_offset)
        return table_error(DwarfAddressTableErrorCode::truncated_input, "truncated contribution header");
    const std::size_t length_field_end = contribution_offset + header_after_length;
    if (length > static_cast<std::uint64_t>(section.size() - length_field_end))
        return table_error(DwarfAddressTableErrorCode::truncated_input, "contribution extends beyond supplied section bytes");
    if (length < 4)
        return table_error(DwarfAddressTableErrorCode::invalid_unit_length, "contribution is too short for its header");

    std::uint64_t version = 0, address_size = 0, segment_size = 0;
    if (!read_uint(section, length_field_end, 2, endian, version) ||
        !read_uint(section, length_field_end + 2, 1, endian, address_size) ||
        !read_uint(section, length_field_end + 3, 1, endian, segment_size))
        return table_error(DwarfAddressTableErrorCode::truncated_input, "truncated contribution header");
    if (version != 5)
        return table_error(DwarfAddressTableErrorCode::unsupported_version, "debug_addr contribution version is not 5");
    if (!valid_address_size(static_cast<std::uint8_t>(address_size)))
        return table_error(DwarfAddressTableErrorCode::invalid_address_size, "address size must be 1, 2, 4, or 8");
    if (segment_size != 0)
        return table_error(DwarfAddressTableErrorCode::unsupported_segment_selector_size,
                           "nonzero segment-selector size is unsupported");

    const std::uint64_t entries_bytes = length - 4;
    if (entries_bytes % address_size != 0)
        return table_error(DwarfAddressTableErrorCode::invalid_unit_length, "address entries do not fill the contribution");
    const std::uint64_t count = entries_bytes / address_size;
    if (count > max_entries)
        return table_error(DwarfAddressTableErrorCode::resource_limit, "address entry limit exceeded");
    const std::uint64_t base = static_cast<std::uint64_t>(length_field_end) + 4;
    if (base > std::numeric_limits<std::uint64_t>::max() - entries_bytes)
        return table_error(DwarfAddressTableErrorCode::address_overflow, "contribution offset overflow");

    DwarfAddressTableResult result;
    result.contribution_base = base;
    result.address_size = static_cast<std::uint8_t>(address_size);
    result.segment_selector_size = static_cast<std::uint8_t>(segment_size);
    result.entry_count = count;
    result.end_offset=base+entries_bytes;
    return result;
}

DwarfAddressResult resolve_dwarf_address_index(
    const std::vector<std::uint8_t>& section, std::uint64_t contribution_base,
    std::uint64_t index, std::uint8_t expected_address_size,
    DwarfAddressTableEndian endian) {
    if (!valid_address_size(expected_address_size))
        return address_error(DwarfAddressTableErrorCode::invalid_address_size, "address size must be 1, 2, 4, or 8");
    if (contribution_base < 4 || contribution_base > section.size())
        return address_error(DwarfAddressTableErrorCode::index_out_of_range, "contribution base is outside supplied section bytes");

    DwarfAddressTableResult parsed;
    bool found=false;
    constexpr std::size_t contribution_limit = 4096;
    std::size_t scan_offset = 0, records = 0;
    for (; scan_offset < section.size() && records < contribution_limit; ++records) {
        parsed=parse_dwarf_address_table(section,scan_offset,endian);
        if(!parsed)return address_error(parsed.error,parsed.message.c_str());
        if(parsed.contribution_base==contribution_base){found=true;break;}
        if(parsed.contribution_base>contribution_base||parsed.end_offset<=scan_offset)break;
        scan_offset=static_cast<std::size_t>(parsed.end_offset);
    }
    if (!found && records == contribution_limit && scan_offset < section.size())
        return address_error(DwarfAddressTableErrorCode::resource_limit,
                             "address contribution scan limit exceeded");
    if(!found)return address_error(DwarfAddressTableErrorCode::index_out_of_range,"base does not identify a contribution");
    if (parsed.address_size != expected_address_size)
        return address_error(DwarfAddressTableErrorCode::address_size_mismatch, "expected address size differs from contribution");
    if (index >= parsed.entry_count)
        return address_error(DwarfAddressTableErrorCode::index_out_of_range, "address index is outside contribution");
    const std::uint64_t width = parsed.address_size;
    if (index > (std::numeric_limits<std::uint64_t>::max() - contribution_base) / width)
        return address_error(DwarfAddressTableErrorCode::address_overflow, "address index offset overflow");
    const std::uint64_t offset = contribution_base + index * width;
    std::uint64_t address = 0;
    if (offset > std::numeric_limits<std::size_t>::max() ||
        !read_uint(section, static_cast<std::size_t>(offset), static_cast<std::size_t>(width), endian, address))
        return address_error(DwarfAddressTableErrorCode::truncated_input, "address entry extends beyond supplied section bytes");
    DwarfAddressResult result;
    result.address = address;
    return result;
}

} // namespace cx::debug
