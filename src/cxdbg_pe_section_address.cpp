// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_pe_section_address.hpp"

#include <algorithm>
#include <limits>
#include <utility>

namespace cx::debug {
namespace {

class PeBytes {
public:
    explicit PeBytes(std::string_view bytes) : bytes_(bytes) {}

    bool contains(std::uint64_t offset, std::uint64_t length) const noexcept {
        return offset <= bytes_.size() && length <= bytes_.size() - offset;
    }

    std::uint16_t u16(std::uint64_t offset) const noexcept {
        return static_cast<std::uint16_t>(byte(offset) |
            (static_cast<std::uint16_t>(byte(offset + 1)) << 8));
    }

    std::uint32_t u32(std::uint64_t offset) const noexcept {
        return static_cast<std::uint32_t>(u16(offset)) |
            (static_cast<std::uint32_t>(u16(offset + 2)) << 16);
    }

    std::uint64_t u64(std::uint64_t offset) const noexcept {
        return static_cast<std::uint64_t>(u32(offset)) |
            (static_cast<std::uint64_t>(u32(offset + 4)) << 32);
    }

    std::string section_name(std::uint64_t offset) const {
        std::string name;
        for (unsigned i = 0; i < 8 && byte(offset + i) != 0; ++i)
            name.push_back(static_cast<char>(byte(offset + i)));
        return name;
    }

private:
    std::uint8_t byte(std::uint64_t offset) const noexcept {
        return static_cast<std::uint8_t>(bytes_[static_cast<std::size_t>(offset)]);
    }
    std::string_view bytes_;
};

PeArchitecture architecture_for(std::uint16_t machine) noexcept {
    switch (machine) {
    case 0x014c: return PeArchitecture::x86;
    case 0x8664: return PeArchitecture::x64;
    case 0x01c0: // ARM
    case 0x01c2: // Thumb
    case 0x01c4: // ARMNT
        return PeArchitecture::arm;
    case 0xaa64: return PeArchitecture::arm64;
    default: return PeArchitecture::unknown;
    }
}

PeAddressSectionTableResult table_error(PeSectionAddressError error,
                                        const char* message) {
    return {error, message, std::nullopt};
}

PeSectionAddressResult address_error(PeSectionAddressError error,
                                      const char* message) {
    return {error, message, std::nullopt};
}

} // namespace

PeAddressSectionTableResult parse_pe_address_sections(std::string_view artifact_bytes) {
    const PeBytes bytes(artifact_bytes);
    if (!bytes.contains(0, 64))
        return table_error(PeSectionAddressError::truncated, "Truncated DOS header");
    if (bytes.u16(0) != 0x5a4d)
        return table_error(PeSectionAddressError::invalid_pe, "Missing DOS signature");

    const std::uint64_t pe = bytes.u32(0x3c);
    if (pe < 64 || pe > 0x7fffffffULL)
        return table_error(PeSectionAddressError::invalid_pe, "Invalid PE header offset");
    if (!bytes.contains(pe, 24))
        return table_error(PeSectionAddressError::truncated, "Truncated PE header");
    if (bytes.u32(pe) != 0x00004550)
        return table_error(PeSectionAddressError::invalid_pe, "Missing PE signature");

    const auto architecture = architecture_for(bytes.u16(pe + 4));
    if (architecture == PeArchitecture::unknown)
        return table_error(PeSectionAddressError::unsupported_architecture,
                           "Unsupported PE machine");
    const bool wide = architecture == PeArchitecture::x64 ||
                      architecture == PeArchitecture::arm64;
    const std::uint16_t count = bytes.u16(pe + 6);
    const std::uint16_t optional_size = bytes.u16(pe + 20);
    const std::uint64_t optional = pe + 24;
    if (!bytes.contains(optional, optional_size))
        return table_error(PeSectionAddressError::truncated, "Truncated optional header");
    if (optional_size < (wide ? 32 : 32))
        return table_error(PeSectionAddressError::invalid_pe, "Optional header lacks image base");
    const auto magic = bytes.u16(optional);
    if (magic != (wide ? 0x20b : 0x10b))
        return table_error(PeSectionAddressError::invalid_pe,
                           "Optional header does not match machine architecture");
    const std::uint64_t image_base = wide ? bytes.u64(optional + 24)
                                          : bytes.u32(optional + 28);
    const std::uint64_t section_start = optional + optional_size;
    if (!bytes.contains(section_start, static_cast<std::uint64_t>(count) * 40))
        return table_error(PeSectionAddressError::truncated, "Truncated section table");

    PeAddressSectionTable table;
    table.architecture = architecture;
    table.image_base = image_base;
    table.sections.reserve(count);
    constexpr std::uint64_t rva_limit = std::uint64_t{1} << 32;
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::uint64_t pos = section_start + static_cast<std::uint64_t>(i) * 40;
        PeAddressSection section;
        section.name = bytes.section_name(pos);
        section.virtual_size = bytes.u32(pos + 8);
        section.virtual_address = bytes.u32(pos + 12);
        section.raw_size = bytes.u32(pos + 16);
        section.raw_offset = bytes.u32(pos + 20);
        const auto extent = std::max(section.virtual_size, section.raw_size);
        if (static_cast<std::uint64_t>(section.virtual_address) + extent > rva_limit)
            return table_error(PeSectionAddressError::address_overflow,
                               "Section exceeds the 32-bit RVA space");
        if (section.raw_size != 0 && section.raw_offset == 0)
            return table_error(PeSectionAddressError::invalid_pe,
                               "Nonempty section has no raw data offset");
        if (section.raw_size != 0 && !bytes.contains(section.raw_offset, section.raw_size))
            return table_error(PeSectionAddressError::truncated, "Truncated section raw data");
        table.sections.push_back(std::move(section));
    }
    return {PeSectionAddressError::none, {}, std::move(table)};
}

PeSectionAddressResult map_codeview_section_address(
    std::string_view artifact_bytes, std::uint16_t section_number,
    std::uint32_t section_offset) {
    auto parsed = parse_pe_address_sections(artifact_bytes);
    if (!parsed)
        return {parsed.error, std::move(parsed.message), std::nullopt};
    const auto& table = *parsed.table;
    if (section_number == 0 || section_number > table.sections.size())
        return address_error(PeSectionAddressError::invalid_section,
                             "CodeView section number is outside the PE section table");
    const auto& section = table.sections[section_number - 1];
    const auto extent = std::max(section.virtual_size, section.raw_size);
    if (section_offset >= extent)
        return address_error(PeSectionAddressError::offset_out_of_range,
                             "Offset is outside the section");

    const std::uint64_t rva = static_cast<std::uint64_t>(section.virtual_address) +
                              section_offset;
    const bool wide = table.architecture == PeArchitecture::x64 ||
                      table.architecture == PeArchitecture::arm64;
    const std::uint64_t va_max = wide ? std::numeric_limits<std::uint64_t>::max()
                                       : std::numeric_limits<std::uint32_t>::max();
    if (rva > std::numeric_limits<std::uint32_t>::max() ||
        table.image_base > va_max || rva > va_max - table.image_base)
        return address_error(PeSectionAddressError::address_overflow,
                             "Address exceeds the architecture's address space");

    PeSectionAddress address;
    address.architecture = table.architecture;
    address.rva = static_cast<std::uint32_t>(rva);
    address.preferred_va = table.image_base + rva;
    if (section_offset < section.raw_size)
        address.file_offset = static_cast<std::uint64_t>(section.raw_offset) + section_offset;
    return {PeSectionAddressError::none, {}, address};
}

} // namespace cx::debug
