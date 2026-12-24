// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_schema_layout.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>

namespace cx::model::capnp::schema {

enum class ListElementError {
    not_a_list,
    missing_element,
    multiple_elements,
    unexpected_arguments,
    unknown_type,
    missing_declaration,
    unknown_declaration,
    ambiguous_declaration,
    declaration_kind_mismatch
};

struct ListDeclarationTarget {
    WireType kind;
    std::string name;
    std::optional<std::uint64_t> id;
};

// All data is owned. element_type describes the immediate element, including
// any nested arguments. list_depth counts all list layers, including the
// outer list. declaration_target describes the innermost element when it is
// a structure or enumeration.
struct ListElementDescription {
    ResolvedType element_type;
    std::size_t list_depth = 0;
    WireType leaf_kind = WireType::void_;
    std::optional<ListDeclarationTarget> declaration_target;
};

// Declaration names are matched against the document's schema-qualified names.
// Missing and ambiguous declarations are reported as errors.
std::expected<ListElementDescription, ListElementError> describe_list_element(
    const LayoutDocument& document, const ResolvedType& type);

std::expected<ListElementDescription, ListElementError> describe_list_element(
    const LayoutDocument& document, const FieldLayout& field);

} // namespace cx::model::capnp::schema
