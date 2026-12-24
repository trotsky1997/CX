// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_pe_exports.hpp"

#include <algorithm>
#include <limits>
#include <utility>

namespace cx::debug {
namespace {

constexpr std::uint64_t rva_space = std::uint64_t{1} << 32;

bool fits(std::string_view bytes, std::uint64_t offset, std::uint64_t size) {
    return offset <= bytes.size() && size <= bytes.size() - offset;
}

// Callers establish the complete field's bounds before reading.
std::uint16_t u16(std::string_view bytes, std::uint64_t offset) {
    const auto i = static_cast<std::size_t>(offset);
    return static_cast<std::uint16_t>(
        static_cast<unsigned char>(bytes[i]) |
        (static_cast<unsigned char>(bytes[i + 1]) << 8));
}

std::uint32_t u32(std::string_view bytes, std::uint64_t offset) {
    const auto i = static_cast<std::size_t>(offset);
    return static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[i])) |
        (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[i + 1])) << 8) |
        (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[i + 2])) << 16) |
        (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[i + 3])) << 24);
}

struct Mapping {
    std::uint64_t offset = 0;
    std::uint64_t available = 0;
};

class FileMap {
public:
    FileMap(std::string_view bytes, const std::vector<PeSectionRange>& sections,
            std::uint64_t section_table, std::uint32_t header_size)
        : bytes_(bytes), sections_(sections), table_(section_table), headers_(header_size) {}

    // Require a single unambiguous file-backed range. Virtual zero fill is
    // never treated as bytes in the file.
    std::optional<Mapping> map(std::uint32_t rva, std::uint64_t size) const {
        if (size > rva_space - rva) return {};
        std::optional<Mapping> result;
        std::uint64_t boundary = rva_space;
        if (rva < headers_) {
            const auto available = std::min<std::uint64_t>(headers_, bytes_.size()) - rva;
            result = Mapping{rva, available};
        }
        for (std::size_t i = 0; i < sections_.size(); ++i) {
            const auto& section = sections_[i];
            if (section.contains_rva(rva)) {
                if (result) return {};
                const std::uint64_t delta = std::uint64_t{rva} - section.virtual_address;
                if (delta >= section.raw_size) return {};
                const std::uint64_t raw = u32(bytes_, table_ + i * 40 + 20);
                const std::uint64_t offset = raw + delta;
                if (!fits(bytes_, offset, 1)) return {};
                result = Mapping{offset, std::min<std::uint64_t>(
                    section.raw_size - delta, bytes_.size() - offset)};
            } else if (section.virtual_address > rva && section.rva_end() > section.virtual_address) {
                boundary = std::min<std::uint64_t>(boundary, section.virtual_address);
            }
        }
        if (!result) return {};
        result->available = std::min({result->available, boundary - rva, rva_space - rva});
        if (size > result->available || !fits(bytes_, result->offset, size)) return {};
        return result;
    }
private:
    std::string_view bytes_;
    const std::vector<PeSectionRange>& sections_;
    std::uint64_t table_;
    std::uint32_t headers_;
};

PeExportParseResult failure(std::string message) {
    return {std::nullopt, std::move(message)};
}

} // namespace

PeExportParseResult parse_pe_exports(std::string_view bytes, const PeExportLimits& limits) {
    const auto debug = parse_pe_debug(bytes);
    if (!debug) return failure("PE debug parsing failed: " + debug.error);

    // The debug interface supplies section RVA ranges. Read the corresponding
    // PE section headers for PointerToRawData, which it does not expose.
    if (!fits(bytes, 0, 64) || u16(bytes, 0) != 0x5a4d)
        return failure("Invalid DOS header");
    const std::uint64_t pe = u32(bytes, 0x3c);
    if (!fits(bytes, pe, 24) || u32(bytes, pe) != 0x00004550)
        return failure("Invalid PE header");
    const auto section_count = u16(bytes, pe + 6);
    const auto optional_size = u16(bytes, pe + 20);
    const std::uint64_t opt = pe + 24;
    if (!fits(bytes, opt, optional_size) || optional_size < 2)
        return failure("Truncated optional header");
    const auto magic = u16(bytes, opt);
    const std::uint64_t directory_offset = magic == 0x10b ? 96 : magic == 0x20b ? 112 : 0;
    if (!directory_offset || optional_size < directory_offset)
        return failure("Invalid optional header");
    const std::uint64_t table = opt + optional_size;
    if (section_count != debug.info->sections.size() || !fits(bytes, table, std::uint64_t{section_count} * 40))
        return failure("Invalid section table");
    for (std::size_t i = 0; i < section_count; ++i) {
        const auto& section = debug.info->sections[i];
        const auto p = table + i * 40;
        if (section.virtual_size != u32(bytes, p + 8) ||
            section.virtual_address != u32(bytes, p + 12) ||
            section.raw_size != u32(bytes, p + 16))
            return failure("Inconsistent section metadata");
        if (section.rva_end() > rva_space)
            return failure("Section RVA range overflows");
    }

    PeExportInfo info;
    info.architecture = debug.info->architecture;
    const auto directory_count = u32(bytes, opt + directory_offset - 4);
    if (directory_count == 0) return {std::move(info), {}};
    if (optional_size < directory_offset + 8)
        return failure("Truncated export data directory");
    const auto export_rva = u32(bytes, opt + directory_offset);
    const auto export_size = u32(bytes, opt + directory_offset + 4);
    if (!export_rva && !export_size) return {std::move(info), {}};
    if (!export_rva || export_size < 40 || std::uint64_t{export_rva} + export_size > rva_space)
        return failure("Invalid export directory range");

    FileMap mapping(bytes, debug.info->sections, table, u32(bytes, opt + 60));
    const auto dir = mapping.map(export_rva, 40);
    if (!dir) return failure("Export directory is not file-backed");
    const auto p = dir->offset;
    const auto module_rva = u32(bytes, p + 12);
    info.ordinal_base = u32(bytes, p + 16);
    const auto function_count = u32(bytes, p + 20);
    const auto name_count = u32(bytes, p + 24);
    const auto functions_rva = u32(bytes, p + 28);
    const auto names_rva = u32(bytes, p + 32);
    const auto ordinals_rva = u32(bytes, p + 36);
    if (function_count > limits.max_functions || name_count > limits.max_names)
        return failure("Export table count exceeds limit");
    if (function_count && std::uint64_t{info.ordinal_base} + function_count - 1 >
            std::numeric_limits<std::uint32_t>::max())
        return failure("Export ordinal range overflows");
    if (name_count && !function_count) return failure("Names without function slots");

    const auto functions = function_count && functions_rva
        ? mapping.map(functions_rva, std::uint64_t{function_count} * 4) : std::nullopt;
    const auto names = name_count && names_rva
        ? mapping.map(names_rva, std::uint64_t{name_count} * 4) : std::nullopt;
    const auto ordinals = name_count && ordinals_rva
        ? mapping.map(ordinals_rva, std::uint64_t{name_count} * 2) : std::nullopt;
    if (function_count && !functions) return failure("Invalid export address table");
    if (name_count && (!names || !ordinals)) return failure("Invalid export name tables");

    std::size_t copied = 0;
    auto read_string = [&](std::uint32_t rva, std::uint64_t end,
                           std::string& out) -> bool {
        if (!rva || rva >= end) return false;
        const auto m = mapping.map(rva, 1);
        if (!m) return false;
        const auto available = std::min(m->available, end - rva);
        // Permit a terminator immediately after max_string_bytes characters.
        const auto remaining = limits.max_total_string_bytes - copied;
        const auto max_chars = std::min(limits.max_string_bytes, remaining);
        const auto scan = std::min<std::uint64_t>(available,
            max_chars == std::numeric_limits<std::size_t>::max() ?
                std::numeric_limits<std::uint64_t>::max() : std::uint64_t{max_chars} + 1);
        for (std::uint64_t i = 0; i < scan; ++i) {
            if (bytes[static_cast<std::size_t>(m->offset + i)] == '\0') {
                if (!i) return false;
                out.assign(bytes.data() + static_cast<std::size_t>(m->offset), static_cast<std::size_t>(i));
                copied += static_cast<std::size_t>(i);
                return true;
            }
        }
        return false;
    };

    if (module_rva && !read_string(module_rva, rva_space, info.module_name))
        return failure("Invalid or oversized export module name");

    // Map EAT indices to output indices so aliases share a single entry.
    const auto absent = std::numeric_limits<std::size_t>::max();
    std::vector<std::size_t> indices(function_count, absent);
    const std::uint64_t export_end = std::uint64_t{export_rva} + export_size;
    for (std::uint32_t i = 0; i < function_count; ++i) {
        const auto rva = u32(bytes, functions->offset + std::uint64_t{i} * 4);
        if (!rva) continue;
        PeExport entry;
        entry.ordinal = info.ordinal_base + i;
        entry.rva = rva;
        if (rva >= export_rva && rva < export_end) {
            std::string target;
            if (!read_string(rva, export_end, target))
                return failure("Invalid or oversized export forwarder");
            entry.forwarder = std::move(target);
        }
        indices[i] = info.exports.size();
        info.exports.push_back(std::move(entry));
    }
    for (std::uint32_t i = 0; i < name_count; ++i) {
        const auto slot = u16(bytes, ordinals->offset + std::uint64_t{i} * 2);
        if (slot >= function_count || indices[slot] == absent)
            return failure("Export name refers to an invalid address slot");
        const auto name_rva = u32(bytes, names->offset + std::uint64_t{i} * 4);
        std::string name;
        if (!read_string(name_rva, rva_space, name))
            return failure("Invalid or oversized export name");
        info.exports[indices[slot]].names.push_back(std::move(name));
    }
    return {std::move(info), {}};
}

} // namespace cx::debug
