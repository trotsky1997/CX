// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_dwarf_string_offsets.hpp"

#include <limits>
#include <utility>

namespace cx::debug {
namespace {

using Error = DwarfStringOffsetsErrorCode;
using Bytes = std::span<const std::byte>;

DwarfStringOffsetsResult failure(Error error, const char* message) {
    DwarfStringOffsetsResult result;
    result.error = error;
    result.message = message;
    return result;
}

// The caller checks the entire byte range before reading.
std::uint64_t read_unsigned(Bytes bytes, std::size_t pos, unsigned width,
                            DwarfStringOffsetsEndian endian) {
    std::uint64_t value = 0;
    for (unsigned i = 0; i < width; ++i) {
        const unsigned n = endian == DwarfStringOffsetsEndian::little
                               ? width - 1 - i : i;
        value = (value << 8) | std::to_integer<std::uint8_t>(bytes[pos + n]);
    }
    return value;
}

} // namespace

DwarfStringOffsetsResult parse_dwarf_string_offsets_contribution(
    Bytes section, std::uint64_t header_offset, DwarfStringOffsetsEndian endian) {
    if (header_offset > section.size())
        return failure(Error::truncated_input, "Contribution offset exceeds section");
    std::size_t pos = static_cast<std::size_t>(header_offset);
    if (section.size() - pos < 4)
        return failure(Error::truncated_input, "Truncated initial length");
    std::uint64_t length = read_unsigned(section, pos, 4, endian);
    pos += 4;
    std::uint8_t width = 4;
    if (length == 0xffffffffu) {
        if (section.size() - pos < 8)
            return failure(Error::truncated_input, "Truncated DWARF64 length");
        length = read_unsigned(section, pos, 8, endian);
        pos += 8;
        width = 8;
    } else if (length >= 0xfffffff0u) {
        return failure(Error::invalid_unit_length, "Reserved initial length");
    }
    if (length < 4)
        return failure(Error::invalid_unit_length, "Length smaller than header");
    if (length > section.size() - pos)
        return failure(Error::truncated_input, "Contribution extends past section");
    const std::size_t end = pos + static_cast<std::size_t>(length);
    if (read_unsigned(section, pos, 2, endian) != 5)
        return failure(Error::unsupported_version, "Expected DWARF version 5");
    if (read_unsigned(section, pos + 2, 2, endian) != 0)
        return failure(Error::malformed_header, "Nonzero contribution padding");
    pos += 4;
    if ((end - pos) % width != 0)
        return failure(Error::invalid_unit_length, "Partial string offset entry");
    DwarfStringOffsetsResult result;
    result.contribution = {header_offset, static_cast<std::uint64_t>(pos),
                           static_cast<std::uint64_t>(end),
                           static_cast<std::uint64_t>((end - pos) / width), width};
    return result;
}

DwarfStringOffsetsResult resolve_dwarf_string_offset(
    Bytes offsets_section, Bytes string_section, std::uint64_t base,
    std::uint64_t index, DwarfStringOffsetsEndian endian,
    std::size_t max_string_bytes, std::size_t max_contributions) {
    std::uint64_t header = 0;
    for (std::size_t count = 0; header < offsets_section.size(); ++count) {
        if (header >= base)
            return failure(Error::invalid_base, "Base is not a contribution entry start");
        if (count == max_contributions)
            return failure(Error::resource_limit, "Contribution scan limit exceeded");
        auto result = parse_dwarf_string_offsets_contribution(offsets_section, header, endian);
        if (!result) return result;
        const auto& c = result.contribution;
        if (base != c.entries_offset) {
            if (base < c.end_offset)
                return failure(Error::invalid_base, "Base is not a contribution entry start");
            header = c.end_offset;
            continue;
        }
        if (index >= c.entry_count)
            return failure(Error::index_out_of_range, "String index exceeds contribution");
        // The index is bounded by the number of complete entries in the section.
        const auto entry = static_cast<std::size_t>(c.entries_offset + index * c.offset_size);
        result.string_offset = read_unsigned(offsets_section, entry, c.offset_size, endian);
        if (result.string_offset >= string_section.size())
            return failure(Error::string_offset_out_of_range, "String offset exceeds section");
        const auto start = static_cast<std::size_t>(result.string_offset);
        std::size_t pos = start;
        while (pos < string_section.size()) {
            if (string_section[pos] == std::byte{0}) {
                result.value.assign(reinterpret_cast<const char*>(string_section.data() + start),
                                    pos - start);
                return result;
            }
            if (pos - start == max_string_bytes)
                return failure(Error::resource_limit, "String length limit exceeded");
            ++pos;
        }
        return failure(Error::unterminated_string, "String has no terminator in section");
    }
    return failure(Error::invalid_base, "Base does not identify a contribution");
}

} // namespace cx::debug
