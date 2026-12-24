// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cxdbg_dwarf_die_index.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace cx::debug {

enum class DwarfScopeQueryStatus {
    ok,
    invalid_index,
    offset_not_found,
    ambiguous_offset
};

enum class DwarfScopeReferenceStatus {
    resolved,
    missing_value,
    invalid_unit,
    offset_overflow,
    target_not_found,
    ambiguous_target,
    unsupported_form,
    cycle
};

// All offsets in this API are offsets in .debug_info, never machine addresses.
struct DwarfScopeReference {
    std::uint64_t attribute = 0;
    std::uint64_t form = 0;
    std::optional<std::uint64_t> encoded_value;
    std::optional<std::uint64_t> target_offset;
    DwarfScopeReferenceStatus status = DwarfScopeReferenceStatus::missing_value;
};

// Values are copied from explicitly present attributes. An absent attribute
// remains absent even when a specification or abstract origin has a value.
struct DwarfScopeSource {
    std::optional<std::uint64_t> file;
    std::optional<std::uint64_t> line;
    std::optional<std::uint64_t> column;
    std::optional<bool> declaration;
};

struct DwarfScopeName {
    std::uint64_t offset = 0;
    std::uint64_t tag = 0;
    std::optional<std::string> name;
};

struct DwarfScopeDie {
    std::uint64_t offset = 0;
    std::uint64_t tag = 0;
    std::optional<std::string> name;
    DwarfScopeSource source;
    std::vector<DwarfScopeReference> references;
};

struct DwarfScopeTypesResult {
    DwarfScopeQueryStatus status = DwarfScopeQueryStatus::ok;
    std::uint64_t offset = 0;
    // Named and unnamed enclosing scope DIEs, outermost first.
    std::vector<DwarfScopeName> parents;
    // Immediate children in the supplied DIE's order.
    std::vector<std::uint64_t> children;
    // Requested DIE, its immediate children, and reachable type, specification,
    // abstract-origin and containing-type DIEs. Each DIE appears once.
    std::vector<DwarfScopeDie> dies;
    // Reference failures are also recorded on the owning DIE's references.
    struct UnresolvedReference {
        std::uint64_t source_offset = 0;
        DwarfScopeReference reference;
    };
    std::vector<UnresolvedReference> unresolved;
    // Invalid parent/child indices or a cycle in the supplied parent chain.
    bool invalid_tree = false;
    explicit operator bool() const noexcept { return status == DwarfScopeQueryStatus::ok; }
};

// Query a caller-owned parsed index. No files, processes or memory are accessed.
// CU-relative references are interpreted relative to the unit's initial length
// field. DW_FORM_ref_addr is relative to .debug_info. Supplementary and
// signature references remain unresolved because the index has no such tables.
DwarfScopeTypesResult describe_dwarf_scope_types(
    const DwarfDieIndexResult& index, std::uint64_t die_offset);

} // namespace cx::debug
