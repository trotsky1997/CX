// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cxdbg_materials.hpp"

namespace cx::debug {
Json debug_material_symbol_lookup(const DebugMaterials&,std::string_view name,bool prefix=false,std::size_t limit=256);
Json debug_material_type_lookup(const DebugMaterials&,std::uint32_t type_index);
Json debug_material_die_lookup(const DebugMaterials&,std::optional<std::uint64_t> offset={},std::size_t limit=256);
Json debug_material_symbol_offset_lookup(const DebugMaterials&,std::uint64_t offset,std::size_t limit=256);
// Only an unambiguous named supported address range is returned.
std::optional<string> debug_material_function_name(const DebugMaterials&,std::uint64_t offset);
// Returns the unique entry address for an exact supported function name.
std::optional<std::uint64_t> debug_material_function_entry(const DebugMaterials&,std::string_view name);
} // namespace cx::debug
