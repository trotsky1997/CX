// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_schema_layout.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace cx::model::capnp::schema {

enum class FieldPlanStatus {
    safe_same_slot,
    safe_move,
    added_with_default,
    removed,
    incompatible_type,
    incompatible_union,
    incompatible_storage,
    unknown_declaration,
    unknown_field,
    default_changed
};

struct FieldEvolutionEntry {
    std::string declaration;
    std::uint16_t ordinal=0;
    std::string old_name;
    std::string new_name;
    ResolvedType old_type;
    ResolvedType new_type;
    FieldStorage old_storage=FieldStorage::none;
    FieldStorage new_storage=FieldStorage::none;
    std::uint64_t old_bit_offset=0;
    std::uint64_t new_bit_offset=0;
    std::uint16_t old_pointer_index=0;
    std::uint16_t new_pointer_index=0;
    std::optional<std::uint16_t> old_discriminant;
    std::optional<std::uint16_t> new_discriminant;
    DefaultValue new_default;
    DefaultValue old_default;
    bool requires_reencode=false;
    FieldPlanStatus status=FieldPlanStatus::unknown_field;
    std::string explanation;
    bool has_old_field=false;
    bool has_new_field=false;
};

struct StructureEvolutionPlan {
    std::string declaration;
    std::vector<FieldEvolutionEntry> fields;
    bool has_old_declaration=false;
    bool has_new_declaration=false;
    bool wire_preservation_known=true;
    std::string explanation;
};

struct FieldEvolutionPlan {
    std::vector<StructureEvolutionPlan> structures;
    bool wire_preservation_known=true;
    std::vector<std::string> unknowns;
};

// Produces a per-structure field mapping from computed Cap'n Proto layouts.
// Declaration names and field ordinals define identity; source names are retained
// for diagnostics only. The documents are used to detect unresolved source forms
// that the layout API cannot represent. This plan describes known field mapping,
// not preservation of unknown wire data: callers must retain that data separately
// if their transformation supports it. Imports, generic wire layouts, groups, and
// non-structure declarations are outside this API's supported boundary.
// wire_preservation_known is false for removals, changed defaults, slot moves
// and incompatible/unknown mappings. safe_move preserves the known logical
// value only through explicit decode/re-encode, never a byte-copy migration.
FieldEvolutionPlan plan_field_evolution(const LayoutDocument& old_layout,
                                        const LayoutDocument& new_layout,
                                        const Document& old_document,
                                        const Document& new_document);

} // namespace cx::model::capnp::schema
