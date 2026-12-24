// SPDX-License-Identifier: Apache-2.0
#include "../src/cxdbg_dwarf_string_offsets.hpp"

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace {
using namespace cx::debug;
using Bytes = std::vector<std::byte>;
using Endian = DwarfStringOffsetsEndian;
using Error = DwarfStringOffsetsErrorCode;

void append(Bytes& bytes, std::uint64_t value, unsigned width, Endian endian) {
    for (unsigned i = 0; i < width; ++i) {
        const unsigned shift = 8 * (endian == Endian::little ? i : width - 1 - i);
        bytes.push_back(static_cast<std::byte>((value >> shift) & 0xff));
    }
}

std::uint64_t contribution(Bytes& bytes, bool dwarf64, Endian endian,
                           const std::vector<std::uint64_t>& entries) {
    const unsigned width = dwarf64 ? 8 : 4;
    const std::uint64_t length = 4 + entries.size() * width;
    if (dwarf64) {
        append(bytes, 0xffffffffu, 4, endian);
        append(bytes, length, 8, endian);
    } else {
        append(bytes, length, 4, endian);
    }
    append(bytes, 5, 2, endian);
    append(bytes, 0, 2, endian);
    const auto base = bytes.size();
    for (auto entry : entries) append(bytes, entry, width, endian);
    return base;
}

void test_valid(Endian endian) {
    Bytes offsets;
    const Bytes strings{std::byte{0}, std::byte{'a'}, std::byte{'b'}, std::byte{0},
                        std::byte{'z'}, std::byte{0}};
    const auto base32 = contribution(offsets, false, endian, {1, 0, 4});
    const auto header64 = offsets.size();
    const auto base64 = contribution(offsets, true, endian, {4, 1});
    auto first = parse_dwarf_string_offsets_contribution(offsets, 0, endian);
    assert(first && first.contribution.entries_offset == base32);
    assert(first.contribution.offset_size == 4 && first.contribution.entry_count == 3);
    assert(first.contribution.end_offset == header64);
    auto second = parse_dwarf_string_offsets_contribution(offsets, header64, endian);
    assert(second && second.contribution.offset_size == 8);
    assert(second.contribution.entries_offset == base64 && second.contribution.entry_count == 2);
    auto text = resolve_dwarf_string_offset(offsets, strings, base32, 0, endian);
    assert(text && text.string_offset == 1 && text.value == "ab");
    auto empty = resolve_dwarf_string_offset(offsets, strings, base32, 1, endian, 0);
    assert(empty && empty.value.empty());
    auto wide = resolve_dwarf_string_offset(offsets, strings, base64, 0, endian);
    assert(wide && wide.string_offset == 4 && wide.value == "z");
    assert(resolve_dwarf_string_offset(offsets, strings, base64, 1, endian).value == "ab");
    assert(resolve_dwarf_string_offset(offsets, strings, base32, 3, endian).error == Error::index_out_of_range);
    assert(resolve_dwarf_string_offset(offsets, strings, base32 + 4, 0, endian).error == Error::invalid_base);
    assert(resolve_dwarf_string_offset(offsets, strings, header64, 0, endian).error == Error::invalid_base);
    assert(resolve_dwarf_string_offset(offsets, strings, base64, 0, endian, 10, 1).error == Error::resource_limit);
    assert(resolve_dwarf_string_offset(offsets, strings, base32, 0, endian, 1).error == Error::resource_limit);
    assert(resolve_dwarf_string_offset(offsets, strings, base32, 0, endian, 2));
    auto owned = resolve_dwarf_string_offset(offsets, strings, base32, 0, endian);
    offsets.clear();
    assert(owned.value == "ab");
}

void test_malformed(Endian endian) {
    Bytes bytes;
    assert(parse_dwarf_string_offsets_contribution(bytes, 0, endian).error == Error::truncated_input);
    append(bytes, 0xfffffff0u, 4, endian);
    assert(parse_dwarf_string_offsets_contribution(bytes, 0, endian).error == Error::invalid_unit_length);
    bytes.clear();
    append(bytes, 0xffffffffu, 4, endian);
    assert(parse_dwarf_string_offsets_contribution(bytes, 0, endian).error == Error::truncated_input);
    append(bytes, std::numeric_limits<std::uint64_t>::max(), 8, endian);
    assert(parse_dwarf_string_offsets_contribution(bytes, 0, endian).error == Error::truncated_input);
    bytes.clear();
    append(bytes, 3, 4, endian);
    assert(parse_dwarf_string_offsets_contribution(bytes, 0, endian).error == Error::invalid_unit_length);
    bytes.clear();
    append(bytes, 4, 4, endian);
    append(bytes, 4, 2, endian);
    append(bytes, 0, 2, endian);
    assert(parse_dwarf_string_offsets_contribution(bytes, 0, endian).error == Error::unsupported_version);
    bytes.clear();
    append(bytes, 4, 4, endian);
    append(bytes, 5, 2, endian);
    append(bytes, 1, 2, endian);
    assert(parse_dwarf_string_offsets_contribution(bytes, 0, endian).error == Error::malformed_header);
    bytes.clear();
    append(bytes, 5, 4, endian);
    append(bytes, 5, 2, endian);
    append(bytes, 0, 2, endian);
    bytes.push_back(std::byte{0});
    assert(parse_dwarf_string_offsets_contribution(bytes, 0, endian).error == Error::invalid_unit_length);
    bytes.clear();
    const auto base = contribution(bytes, true, endian,
                                   {std::numeric_limits<std::uint64_t>::max(), 0});
    const Bytes unterminated{std::byte{'x'}};
    assert(resolve_dwarf_string_offset(bytes, unterminated, base, 0, endian).error == Error::string_offset_out_of_range);
    assert(resolve_dwarf_string_offset(bytes, unterminated, base, 1, endian).error == Error::unterminated_string);
    assert(resolve_dwarf_string_offset(bytes, {}, base, 1, endian).error == Error::string_offset_out_of_range);
    assert(resolve_dwarf_string_offset(bytes, unterminated, base, std::numeric_limits<std::uint64_t>::max(), endian).error == Error::index_out_of_range);
    assert(parse_dwarf_string_offsets_contribution(bytes, std::numeric_limits<std::uint64_t>::max(), endian).error == Error::truncated_input);
}
} // namespace

int main() {
    test_valid(Endian::little);
    test_valid(Endian::big);
    test_malformed(Endian::little);
    test_malformed(Endian::big);
}
