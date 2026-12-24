// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

namespace cx::debug {
struct DwarfDieIndexResult;
namespace pdb { class SymbolLookup; }
struct MaterialLine {
    std::uint64_t offset = 0, length = 0;
    string source, unit;
    std::uint32_t line = 0;
    std::optional<std::uint32_t> column;
};
struct DebugMaterials {
    Path program;
    std::optional<Path> symbols;
    string format = "unknown", address_kind = "unavailable", status = "unavailable";
    bool parsed = false;
    std::vector<MaterialLine> lines;
    Json metadata = Json::object(), issues = Json::array();
    // Owning immutable indexes over only the explicitly selected artifacts.
    std::shared_ptr<const DwarfDieIndexResult> dwarf_dies;
    std::shared_ptr<const pdb::SymbolLookup> pdb_lookup;
};

// Only supplied bytes are parsed. Embedded debug/source paths remain data.
DebugMaterials parse_debug_materials(std::span<const std::byte> program,
    const Path& program_identity, std::optional<std::span<const std::byte>> symbols = {},
    const std::optional<Path>& symbols_identity = {});

// Opens only these explicitly selected local files, confined to this workspace.
DebugMaterials load_debug_materials(const Path& root, const Path& program,
    const std::optional<Path>& symbols = {});
Json debug_materials_json(const DebugMaterials&);
Json load_debug_dwarf_ranges(const Path& root, const Path& program,
    std::string_view mode, std::uint64_t offset, std::uint64_t initial_base);
Json load_debug_dwarf_index(const Path& root,const Path& program,std::string_view table,std::uint64_t base,std::uint64_t index);
Json debug_material_sources(const DebugMaterials&);
Json debug_material_line_lookup(const DebugMaterials&, const string& source,
    std::uint32_t line, std::optional<std::uint32_t> column = {});
Json debug_material_offset_lookup(const DebugMaterials&, std::uint64_t offset);
std::optional<std::uint64_t> debug_material_offset(std::string_view);
int symbols_command(const Options&);
} // namespace cx::debug
