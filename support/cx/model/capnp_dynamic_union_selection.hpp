// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_dynamic_write.hpp"
#include <cstddef>
#include <span>
#include <string_view>

namespace cx::model::capnp::dynamic {

// Field pointers refer to the supplied layout and remain valid while it is unchanged.
struct UnionSelection {
    const schema::FieldLayout* field;
    std::uint64_t discriminant_bit_offset;
    std::uint16_t discriminant;
};

// Resolve a JSON member name to its union tag. Ordinary fields are rejected.
Result<UnionSelection> resolve_union_member(const schema::StructureLayout& structure,
                                            std::string_view member_name,
                                            std::string_view path = "$" );

// Read the active member from the struct's data section, excluding its pointer section.
Result<UnionSelection> read_union_member(const schema::StructureLayout& structure,
                                         std::span<const std::byte> data,
                                         std::string_view path = "$" );

// Set only the discriminant in the data section. The caller writes the selected
// field using its normal field encoder, including schema default XOR handling.
Result<UnionSelection> select_union_member(const schema::StructureLayout& structure,
                                           std::span<std::byte> data,
                                           std::string_view member_name,
                                           std::string_view path = "$" );

} // namespace cx::model::capnp::dynamic
