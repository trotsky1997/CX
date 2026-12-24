// SPDX-License-Identifier: Apache-2.0
#include "capnp_schema_list_element.hpp"

namespace cx::model::capnp::schema {
namespace {

bool is_primitive(WireType kind) noexcept {
    switch (kind) {
    case WireType::void_:
    case WireType::boolean:
    case WireType::int8:
    case WireType::int16:
    case WireType::int32:
    case WireType::int64:
    case WireType::uint8:
    case WireType::uint16:
    case WireType::uint32:
    case WireType::uint64:
    case WireType::float32:
    case WireType::float64:
    case WireType::text:
    case WireType::data:
        return true;
    default:
        return false;
    }
}

std::expected<ListDeclarationTarget, ListElementError> find_target(
    const LayoutDocument& document, const ResolvedType& type) {
    if (type.declaration.empty())
        return std::unexpected(ListElementError::missing_declaration);

    std::optional<ListDeclarationTarget> target;
    for (const auto& structure : document.structures) {
        if (structure.name != type.declaration) continue;
        if (target) return std::unexpected(ListElementError::ambiguous_declaration);
        target = ListDeclarationTarget{WireType::structure, structure.name, structure.id};
    }
    for (const auto& enumeration : document.enumerations) {
        if (enumeration.name != type.declaration) continue;
        if (target) return std::unexpected(ListElementError::ambiguous_declaration);
        target = ListDeclarationTarget{WireType::enumeration, enumeration.name, enumeration.id};
    }
    if (!target) return std::unexpected(ListElementError::unknown_declaration);
    if (target->kind != type.kind)
        return std::unexpected(ListElementError::declaration_kind_mismatch);
    return *target;
}

} // namespace

std::expected<ListElementDescription, ListElementError> describe_list_element(
    const LayoutDocument& document, const ResolvedType& type) {
    if (type.kind != WireType::list)
        return std::unexpected(ListElementError::not_a_list);

    std::size_t depth = 0;
    const ResolvedType* current = &type;
    while (current->kind == WireType::list) {
        if (current->arguments.empty())
            return std::unexpected(ListElementError::missing_element);
        if (current->arguments.size() != 1)
            return std::unexpected(ListElementError::multiple_elements);
        ++depth;
        current = &current->arguments.front();
    }

    const bool declared = current->kind == WireType::structure ||
                          current->kind == WireType::enumeration;
    if (!declared && !is_primitive(current->kind))
        return std::unexpected(ListElementError::unknown_type);
    if (!current->arguments.empty())
        return std::unexpected(ListElementError::unexpected_arguments);

    std::optional<ListDeclarationTarget> target;
    if (declared) {
        auto found = find_target(document, *current);
        if (!found) return std::unexpected(found.error());
        target = *found;
    }
    return ListElementDescription{type.arguments.front(), depth, current->kind, target};
}

std::expected<ListElementDescription, ListElementError> describe_list_element(
    const LayoutDocument& document, const FieldLayout& field) {
    return describe_list_element(document, field.type);
}

} // namespace cx::model::capnp::schema
