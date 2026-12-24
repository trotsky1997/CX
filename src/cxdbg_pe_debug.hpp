// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cx::debug {

enum class PeArchitecture { x86, x64, arm, arm64, unknown };

struct PeSectionRange {
    std::string name;
    std::uint32_t virtual_address = 0;
    std::uint32_t virtual_size = 0;
    std::uint32_t raw_size = 0;

    // Half-open RVA range, sized by max(virtual_size, raw_size).
    std::uint64_t rva_end() const noexcept;
    bool contains_rva(std::uint32_t rva) const noexcept;
};

struct PeDebugEntry {
    std::uint32_t characteristics = 0;
    std::uint32_t timestamp = 0;
    std::uint16_t major_version = 0;
    std::uint16_t minor_version = 0;
    std::uint32_t type = 0;
    std::uint32_t data_size = 0;
    std::uint32_t data_rva = 0;
    std::uint32_t data_file_offset = 0;
};

struct PeRsdsRecord {
    std::uint8_t guid[16]{};
    std::uint32_t age = 0;
    std::string pdb_path;
};

struct PeDebugInfo {
    PeArchitecture architecture = PeArchitecture::unknown;
    std::uint16_t machine = 0;
    std::uint64_t image_base = 0;
    std::vector<PeSectionRange> sections;
    std::vector<PeDebugEntry> debug_entries;
    std::optional<PeRsdsRecord> rsds;
};

struct PeDebugParseResult {
    std::optional<PeDebugInfo> info;
    std::string error;
    explicit operator bool() const noexcept { return info.has_value(); }
};

// Parses only the caller-supplied artifact bytes. Does not open paths,
// resolve symbols, hash contents, or access process memory.
PeDebugParseResult parse_pe_debug(std::string_view artifact_bytes);

} // namespace cx::debug
