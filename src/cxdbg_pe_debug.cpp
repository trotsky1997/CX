// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_pe_debug.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>

namespace cx::debug {
namespace {

class Reader {
public:
    explicit Reader(std::string_view bytes) : bytes_(bytes) {}

    bool range(std::uint64_t offset, std::uint64_t length) const noexcept {
        return offset <= bytes_.size() && length <= bytes_.size() - offset;
    }
    bool u16(std::uint64_t offset, std::uint16_t& value) const noexcept {
        if (!range(offset, 2)) return false;
        const auto* p = reinterpret_cast<const unsigned char*>(bytes_.data() + offset);
        value = static_cast<std::uint16_t>(p[0] | (static_cast<unsigned>(p[1]) << 8));
        return true;
    }
    bool u32(std::uint64_t offset, std::uint32_t& value) const noexcept {
        if (!range(offset, 4)) return false;
        const auto* p = reinterpret_cast<const unsigned char*>(bytes_.data() + offset);
        value = static_cast<std::uint32_t>(p[0]) |
                (static_cast<std::uint32_t>(p[1]) << 8) |
                (static_cast<std::uint32_t>(p[2]) << 16) |
                (static_cast<std::uint32_t>(p[3]) << 24);
        return true;
    }
    bool u64(std::uint64_t offset, std::uint64_t& value) const noexcept {
        std::uint32_t lo = 0, hi = 0;
        if (!u32(offset, lo) || !u32(offset + 4, hi)) return false;
        value = lo | (static_cast<std::uint64_t>(hi) << 32);
        return true;
    }
    bool bytes(std::uint64_t offset, std::uint64_t length, const char*& data) const noexcept {
        if (!range(offset, length)) return false;
        data = bytes_.data() + offset;
        return true;
    }
    std::uint64_t size() const noexcept { return bytes_.size(); }

private:
    std::string_view bytes_;
};

PeDebugParseResult failure(std::string message) {
    return {std::nullopt, std::move(message)};
}

bool map_rva(const Reader& r, std::uint32_t rva, std::uint32_t length,
             std::uint64_t headers_size, const std::vector<PeSectionRange>& sections,
             std::uint64_t& file_offset) {
    if (rva < headers_size && r.range(rva, length)) {
        file_offset = rva;
        return true;
    }
    for (const auto& section : sections) {
        if (rva < section.virtual_address) continue;
        const std::uint64_t delta = static_cast<std::uint64_t>(rva) - section.virtual_address;
        if (delta > section.raw_size || length > section.raw_size - delta) continue;
        const std::uint64_t raw = static_cast<std::uint64_t>(section.raw_size);
        if (delta > std::numeric_limits<std::uint64_t>::max() - raw) continue;
        // raw file offset is filled by the caller-specific mapping below.
        (void)raw;
    }
    return false;
}

struct SectionLocation {
    PeSectionRange range;
    std::uint32_t raw_offset = 0;
};

bool map_rva(const Reader& r, std::uint32_t rva, std::uint32_t length,
             std::uint32_t headers_size, const std::vector<SectionLocation>& sections,
             std::uint64_t& file_offset) {
    if (rva < headers_size && r.range(rva, length)) {
        file_offset = rva;
        return true;
    }
    for (const auto& section : sections) {
        if (rva < section.range.virtual_address) continue;
        const std::uint64_t delta = static_cast<std::uint64_t>(rva) - section.range.virtual_address;
        if (delta > section.range.raw_size || length > section.range.raw_size - delta) continue;
        const std::uint64_t candidate = static_cast<std::uint64_t>(section.raw_offset) + delta;
        if (!r.range(candidate, length)) continue;
        file_offset = candidate;
        return true;
    }
    return false;
}

} // namespace

std::uint64_t PeSectionRange::rva_end() const noexcept {
    return static_cast<std::uint64_t>(virtual_address) + std::max(virtual_size, raw_size);
}

bool PeSectionRange::contains_rva(std::uint32_t rva) const noexcept {
    return rva >= virtual_address && static_cast<std::uint64_t>(rva) < rva_end();
}

PeDebugParseResult parse_pe_debug(std::string_view artifact_bytes) {
    const Reader r(artifact_bytes);
    std::uint16_t dos_magic = 0;
    std::uint32_t pe_offset = 0;
    if (!r.u16(0, dos_magic) || dos_magic != 0x5a4d) return failure("truncated or invalid DOS header");
    if (!r.u32(0x3c, pe_offset)) return failure("truncated DOS header");
    std::uint32_t signature = 0;
    if (!r.u32(pe_offset, signature)) return failure("truncated PE signature");
    if (signature != 0x00004550) return failure("invalid PE signature");

    const std::uint64_t coff = static_cast<std::uint64_t>(pe_offset) + 4;
    std::uint16_t machine = 0, section_count = 0, optional_size = 0;
    if (!r.u16(coff, machine) || !r.u16(coff + 2, section_count) || !r.u16(coff + 16, optional_size))
        return failure("truncated COFF header");
    if (section_count > 4096) return failure("unsupported section count");
    const std::uint64_t optional = coff + 20;
    if (!r.range(optional, optional_size)) return failure("truncated optional header");
    std::uint16_t magic = 0;
    if (!r.u16(optional, magic)) return failure("truncated optional header");
    const bool pe32 = magic == 0x10b;
    if (!pe32 && magic != 0x20b) return failure("unsupported PE optional-header format");
    const std::uint64_t minimum = pe32 ? 96 : 112;
    if (optional_size < minimum) return failure("truncated PE optional header");

    PeDebugInfo info;
    info.machine = machine;
    switch (machine) {
        case 0x014c: info.architecture = PeArchitecture::x86; break;
        case 0x8664: info.architecture = PeArchitecture::x64; break;
        case 0x01c0: case 0x01c4: info.architecture = PeArchitecture::arm; break;
        case 0xaa64: info.architecture = PeArchitecture::arm64; break;
        default: info.architecture = PeArchitecture::unknown; break;
    }
    if ((pe32 && info.architecture == PeArchitecture::x64) ||
        (!pe32 && (info.architecture == PeArchitecture::x86 || info.architecture == PeArchitecture::arm)))
        return failure("unsupported machine and optional-header combination");
    if (pe32) {
        std::uint32_t base = 0;
        if (!r.u32(optional + 28, base)) return failure("truncated image base");
        info.image_base = base;
    } else if (!r.u64(optional + 24, info.image_base)) return failure("truncated image base");

    std::uint32_t headers_size = 0, directory_count = 0;
    if (!r.u32(optional + 60, headers_size)) return failure("truncated size of headers");
    const std::uint64_t count_offset = optional + (pe32 ? 92 : 108);
    if (!r.u32(count_offset, directory_count)) return failure("truncated data-directory count");
    const std::uint64_t directory_base = optional + (pe32 ? 96 : 112);

    const std::uint64_t section_table = optional + optional_size;
    if (!r.range(section_table, static_cast<std::uint64_t>(section_count) * 40))
        return failure("truncated section table");
    std::vector<SectionLocation> sections;
    sections.reserve(section_count);
    for (std::uint16_t i = 0; i < section_count; ++i) {
        const std::uint64_t at = section_table + static_cast<std::uint64_t>(i) * 40;
        const char* name = nullptr;
        std::uint32_t virtual_size = 0, virtual_address = 0, raw_size = 0, raw_offset = 0;
        if (!r.bytes(at, 8, name) || !r.u32(at + 8, virtual_size) || !r.u32(at + 12, virtual_address) ||
            !r.u32(at + 16, raw_size) || !r.u32(at + 20, raw_offset))
            return failure("truncated section entry");
        std::size_t name_size = 0;
        while (name_size < 8 && name[name_size] != '\0') ++name_size;
        SectionLocation location;
        location.range.name.assign(name, name_size);
        location.range.virtual_address = virtual_address;
        location.range.virtual_size = virtual_size;
        location.range.raw_size = raw_size;
        location.raw_offset = raw_offset;
        sections.push_back(std::move(location));
        info.sections.push_back(sections.back().range);
    }

    if (directory_count <= 6) return {std::move(info), "PE has no debug data directory"};
    if (optional_size < (pe32 ? 96u : 112u) + 7u * 8u) return failure("truncated debug data-directory entry");
    std::uint32_t debug_rva = 0, debug_size = 0;
    if (!r.u32(directory_base + 6u * 8u, debug_rva) || !r.u32(directory_base + 6u * 8u + 4, debug_size))
        return failure("truncated debug data-directory entry");
    if (debug_rva == 0 || debug_size == 0) return {std::move(info), "PE has no debug directory"};
    if (debug_size % 28 != 0) return failure("unsupported debug-directory size");
    std::uint64_t debug_offset = 0;
    if (!map_rva(r, debug_rva, debug_size, headers_size, sections, debug_offset))
        return failure("debug directory RVA is outside file-backed sections");

    for (std::uint32_t pos = 0; pos < debug_size; pos += 28) {
        const std::uint64_t at = debug_offset + pos;
        PeDebugEntry entry;
        if (!r.u32(at, entry.characteristics) || !r.u32(at + 4, entry.timestamp) ||
            !r.u16(at + 8, entry.major_version) || !r.u16(at + 10, entry.minor_version) ||
            !r.u32(at + 12, entry.type) || !r.u32(at + 16, entry.data_size) ||
            !r.u32(at + 20, entry.data_rva) || !r.u32(at + 24, entry.data_file_offset))
            return failure("truncated debug-directory entry");
        info.debug_entries.push_back(entry);
        if (entry.type != 2 || entry.data_size < 24) continue;
        std::uint64_t record_offset = entry.data_file_offset;
        if (!r.range(record_offset, entry.data_size) &&
            !map_rva(r, entry.data_rva, entry.data_size, headers_size, sections, record_offset))
            return failure("CodeView record is truncated or outside file-backed sections");
        const char* signature = nullptr;
        if (!r.bytes(record_offset, 4, signature)) return failure("truncated CodeView signature");
        if (std::memcmp(signature, "RSDS", 4) != 0) continue;
        if (entry.data_size < 25) return failure("truncated RSDS record");
        const char* record = nullptr;
        if (!r.bytes(record_offset, entry.data_size, record)) return failure("truncated RSDS record");
        PeRsdsRecord rsds;
        std::memcpy(rsds.guid, record + 4, 16);
        if (!r.u32(record_offset + 20, rsds.age)) return failure("truncated RSDS age");
        const char* path = record + 24;
        const std::size_t capacity = entry.data_size - 24;
        const void* terminator = std::memchr(path, '\0', capacity);
        if (!terminator) return failure("unterminated RSDS PDB path");
        const auto path_length = static_cast<const char*>(terminator) - path;
        if (path_length == 0) return failure("empty RSDS PDB path");
        rsds.pdb_path.assign(path, static_cast<std::size_t>(path_length));
        info.rsds = std::move(rsds);
        break;
    }
    return {std::move(info), {}};
}

} // namespace cx::debug
