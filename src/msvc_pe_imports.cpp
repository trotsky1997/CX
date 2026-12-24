// SPDX-License-Identifier: Apache-2.0
#include "msvc_pe_imports.hpp"
#include "cxdbg_pe_section_address.hpp"

#include <algorithm>
#include <cstdint>
#include <utility>

namespace cx::msvc {
namespace {

constexpr std::uint64_t rva_limit = std::uint64_t{1} << 32;
constexpr std::size_t max_modules = 4096;
constexpr std::size_t max_dll_bytes = 4096;

bool fits(std::string_view bytes, std::uint64_t offset, std::uint64_t size) {
    return offset <= bytes.size() && size <= bytes.size() - offset;
}

// The caller establishes bounds before reading fields.
std::uint16_t u16(std::string_view bytes, std::uint64_t offset) {
    const auto p = static_cast<std::size_t>(offset);
    return static_cast<std::uint16_t>(static_cast<unsigned char>(bytes[p]) |
        (static_cast<unsigned char>(bytes[p + 1]) << 8));
}

std::uint32_t u32(std::string_view bytes, std::uint64_t offset) {
    return static_cast<std::uint32_t>(u16(bytes, offset)) |
        (static_cast<std::uint32_t>(u16(bytes, offset + 2)) << 16);
}

struct Mapping {
    std::uint64_t offset;
    std::uint64_t available;
};

class FileMap {
public:
    FileMap(std::string_view bytes, const cx::debug::PeAddressSectionTable& table,
            std::uint32_t headers)
        : bytes_(bytes), table_(table), headers_(headers) {}

    // Limit the mapping at every subsequent section boundary, including
    // virtual-only sections, so a range cannot silently cross an overlap.
    std::optional<Mapping> map(std::uint32_t rva, std::uint64_t size) const {
        if (!size || size > rva_limit - rva) return {};
        std::optional<Mapping> result;
        std::uint64_t boundary = rva_limit;
        if (rva < headers_) {
            if (!fits(bytes_, rva, 1)) return {};
            result = Mapping{rva, std::min<std::uint64_t>(headers_ - rva,
                                                        bytes_.size() - rva)};
        }
        for (const auto& section : table_.sections) {
            const auto start = std::uint64_t{section.virtual_address};
            const auto extent = std::max(section.virtual_size, section.raw_size);
            const auto end = start + extent;
            if (!extent) continue;
            if (rva >= start && rva < end) {
                if (result) return {};
                const auto delta = std::uint64_t{rva} - start;
                if (delta >= section.raw_size) return {};
                const auto offset = std::uint64_t{section.raw_offset} + delta;
                if (!fits(bytes_, offset, 1)) return {};
                result = Mapping{offset, std::min<std::uint64_t>(section.raw_size - delta,
                                                               bytes_.size() - offset)};
            } else if (start > rva) {
                boundary = std::min(boundary, start);
            }
        }
        if (!result) return {};
        result->available = std::min(result->available, boundary - rva);
        if (size > result->available) return {};
        return result;
    }

    std::optional<std::string> dll_name(std::uint32_t rva) const {
        if (!rva) return {};
        const auto mapped = map(rva, 1);
        if (!mapped) return {};
        const auto limit = std::min<std::uint64_t>(mapped->available, max_dll_bytes + 1);
        std::string name;
        for (std::uint64_t i = 0; i < limit; ++i) {
            const auto c = bytes_[static_cast<std::size_t>(mapped->offset + i)];
            if (!c) {
                if (name.empty()) return {};
                return name;
            }
            name.push_back(c);
        }
        return {};
    }

private:
    std::string_view bytes_;
    const cx::debug::PeAddressSectionTable& table_;
    std::uint32_t headers_;
};

PeImportParseResult failure(std::string message) {
    return {std::nullopt, std::move(message)};
}

// Only the descriptor's DLL name is followed. Thunk tables and bound
// addresses are deliberately not interpreted as file-backed DLL names.
bool read_directory(std::string_view bytes, const FileMap& mapping,
                    const cx::debug::PeAddressSectionTable& table,
                    std::uint32_t rva, std::uint32_t size, bool delayed,
                    PeImportInfo& info, std::string& error) {
    if (!rva && !size) return true;
    const std::uint64_t stride = delayed ? 32 : 20;
    if (!rva || size < stride || std::uint64_t{rva} + size > rva_limit) {
        error = "Invalid import directory range";
        return false;
    }
    const auto dir = mapping.map(rva, size);
    if (!dir) {
        error = "Import directory is not unambiguously file-backed";
        return false;
    }
    const auto count = std::uint64_t{size} / stride;
    for (std::uint64_t i = 0; i < count; ++i) {
        const auto p = dir->offset + i * stride;
        bool zero = true;
        for (std::uint64_t j = 0; j < stride; j += 4) {
            if (u32(bytes, p + j)) {
                zero = false;
                break;
            }
        }
        if (zero) return true;
        if (info.modules.size() >= max_modules) {
            error = "Import module count exceeds limit";
            return false;
        }
        std::uint32_t name_rva;
        if (delayed) {
            const auto attributes = u32(bytes, p);
            if (attributes & ~std::uint32_t{1}) {
                error = "Unsupported delay import attributes";
                return false;
            }
            const auto name = u32(bytes, p + 4);
            if (attributes & 1) {
                name_rva = name;
            } else {
                // Legacy descriptors store 32-bit VAs. Subtract the actual
                // preferred image base only when the result is representable.
                if (!name || std::uint64_t{name} < table.image_base ||
                    std::uint64_t{name} - table.image_base >= rva_limit) {
                    error = "Invalid legacy delay import name VA";
                    return false;
                }
                name_rva = static_cast<std::uint32_t>(std::uint64_t{name} - table.image_base);
            }
        } else {
            name_rva = u32(bytes, p + 12);
        }
        auto name = mapping.dll_name(name_rva);
        if (!name) {
            error = "Invalid or unterminated import DLL name";
            return false;
        }
        info.modules.push_back({std::move(*name), delayed});
    }
    error = "Import directory lacks a terminating zero descriptor";
    return false;
}

} // namespace

PeImportParseResult parse_pe_imports(std::string_view bytes) {
    auto parsed = cx::debug::parse_pe_address_sections(bytes);
    if (!parsed) return failure("PE section parsing failed: " + parsed.message);
    const auto& table = *parsed.table;

    // The section parser validates the DOS/PE headers, optional-header
    // extent and architecture/magic agreement. Check the directory fields
    // against the declared optional-header size before reading them.
    const auto pe = std::uint64_t{u32(bytes, 0x3c)};
    const auto opt = pe + 24;
    const auto opt_size = u16(bytes, pe + 20);
    const auto magic = u16(bytes, opt);
    const std::uint64_t dir_offset = magic == 0x10b ? 96 : magic == 0x20b ? 112 : 0;
    if (!dir_offset || opt_size < dir_offset)
        return failure("Optional header lacks data directory count");
    const auto count = u32(bytes, opt + dir_offset - 4);
    if (std::uint64_t{count} * 8 > opt_size - dir_offset)
        return failure("Truncated data directory table");

    PeImportInfo info;
    info.architecture = table.architecture;
    const FileMap mapping(bytes, table, u32(bytes, opt + 60));
    for (const std::uint32_t index : {1u, 13u}) {
        if (index >= count) continue;
        const auto p = opt + dir_offset + std::uint64_t{index} * 8;
        std::string error;
        if (!read_directory(bytes, mapping, table, u32(bytes, p), u32(bytes, p + 4),
                            index == 13, info, error))
            return failure(std::move(error));
    }
    return {std::move(info), {}};
}

} // namespace cx::msvc
