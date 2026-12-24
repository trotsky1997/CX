// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cxdbg_pe_debug.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cx::debug {

enum class PeSectionAddressError {
    none,
    invalid_pe,
    unsupported_architecture,
    truncated,
    invalid_section,
    offset_out_of_range,
    address_overflow
};

struct PeAddressSection {
    std::string name;
    std::uint32_t virtual_address = 0;
    std::uint32_t virtual_size = 0;
    std::uint32_t raw_size = 0;
    std::uint32_t raw_offset = 0;
};

struct PeSectionAddress {
    PeArchitecture architecture = PeArchitecture::unknown;
    std::uint32_t rva = 0;
    std::uint64_t preferred_va = 0;
    // Absent for bytes in the zero-filled virtual tail.
    std::optional<std::uint64_t> file_offset;
};

struct PeSectionAddressResult {
    PeSectionAddressError error = PeSectionAddressError::none;
    std::string message;
    std::optional<PeSectionAddress> address;
    explicit operator bool() const noexcept {
        return error == PeSectionAddressError::none && address.has_value();
    }
};

struct PeAddressSectionTable {
    PeArchitecture architecture = PeArchitecture::unknown;
    std::uint64_t image_base = 0;
    // Original PE section table order. CodeView section numbers are 1-based.
    std::vector<PeAddressSection> sections;
};

struct PeAddressSectionTableResult {
    PeSectionAddressError error = PeSectionAddressError::none;
    std::string message;
    std::optional<PeAddressSectionTable> table;
    explicit operator bool() const noexcept {
        return error == PeSectionAddressError::none && table.has_value();
    }
};

// Reads the PE file's actual section table from caller-supplied bytes.
// Supports x86, x64, ARM and ARM64 PE images. No filesystem access occurs.
PeAddressSectionTableResult parse_pe_address_sections(std::string_view artifact_bytes);

// Maps a 1-based CodeView section number and section-relative byte offset.
// The offset must be inside max(VirtualSize, SizeOfRawData). The preferred
// address uses the image's preferred base and does not account for relocation.
PeSectionAddressResult map_codeview_section_address(
    std::string_view artifact_bytes, std::uint16_t section,
    std::uint32_t section_offset);

} // namespace cx::debug
