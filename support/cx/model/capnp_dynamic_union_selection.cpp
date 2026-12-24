// SPDX-License-Identifier: Apache-2.0
#include "capnp_dynamic_union_selection.hpp"

namespace cx::model::capnp::dynamic {
namespace {

Result<std::size_t> discriminant_byte_offset(const schema::StructureLayout& structure,
                                             std::size_t size,
                                             std::string_view path) {
    if (!structure.discriminant_bit_offset ||
        *structure.discriminant_bit_offset % 16 != 0)
        return std::unexpected(Error{ErrorCode::invalid_layout, std::string(path),
                                     "Missing or unaligned union discriminant"});
    const auto offset = *structure.discriminant_bit_offset / 8;
    if (offset > size || size - static_cast<std::size_t>(offset) < 2)
        return std::unexpected(Error{ErrorCode::invalid_layout, std::string(path),
                                     "Union discriminant exceeds data section"});
    return static_cast<std::size_t>(offset);
}

Result<UnionSelection> selection_for_tag(const schema::StructureLayout& structure,
                                          std::uint16_t tag,
                                          std::string_view path) {
    if (!structure.discriminant_bit_offset || *structure.discriminant_bit_offset % 16 != 0)
        return std::unexpected(Error{ErrorCode::invalid_layout, std::string(path),
                                     "Missing or unaligned union discriminant"});
    const schema::FieldLayout* found = nullptr;
    for (const auto& field : structure.fields) {
        if (field.discriminant && *field.discriminant == tag) {
            if (found)
                return std::unexpected(Error{ErrorCode::invalid_layout, std::string(path),
                                             "Duplicate union discriminant"});
            found = &field;
        }
    }
    if (!found)
        return std::unexpected(Error{ErrorCode::invalid_layout, std::string(path),
                                     "Unknown union discriminant"});
    return UnionSelection{found, *structure.discriminant_bit_offset, tag};
}

} // namespace

Result<UnionSelection> resolve_union_member(const schema::StructureLayout& structure,
                                            std::string_view member_name,
                                            std::string_view path) {
    const auto member_path = detail::member_path(path, member_name);
    const schema::FieldLayout* found = nullptr;
    for (const auto& field : structure.fields) {
        if (field.name == member_name) {
            if (found)
                return std::unexpected(Error{ErrorCode::invalid_layout, member_path,
                                             "Duplicate field name in layout"});
            found = &field;
        }
    }
    if (!found)
        return std::unexpected(Error{ErrorCode::unknown_field, member_path, "Unknown field"});
    if (!found->discriminant)
        return std::unexpected(Error{ErrorCode::type_mismatch, member_path,
                                     "Field is not a union member"});
    return selection_for_tag(structure, *found->discriminant, member_path);
}

Result<UnionSelection> read_union_member(const schema::StructureLayout& structure,
                                         std::span<const std::byte> data,
                                         std::string_view path) {
    auto offset = discriminant_byte_offset(structure, data.size(), path);
    if (!offset) return std::unexpected(offset.error());
    const auto tag = static_cast<std::uint16_t>(
        std::to_integer<unsigned>(data[*offset]) |
        (std::to_integer<unsigned>(data[*offset + 1]) << 8));
    return selection_for_tag(structure, tag, path);
}

Result<UnionSelection> select_union_member(const schema::StructureLayout& structure,
                                           std::span<std::byte> data,
                                           std::string_view member_name,
                                           std::string_view path) {
    auto selected = resolve_union_member(structure, member_name, path);
    if (!selected) return std::unexpected(selected.error());
    auto offset = discriminant_byte_offset(structure, data.size(), path);
    if (!offset) return std::unexpected(offset.error());
    data[*offset] = static_cast<std::byte>(selected->discriminant & 0xffu);
    data[*offset + 1] = static_cast<std::byte>(selected->discriminant >> 8);
    return selected;
}

} // namespace cx::model::capnp::dynamic
