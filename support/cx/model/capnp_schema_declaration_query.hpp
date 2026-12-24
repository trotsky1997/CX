// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_interface_index.hpp"
#include "capnp_schema.hpp"
#include "capnp_schema_field_lookup.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace cx::model::capnp::schema {

// Summary of a direct nested declaration owned independently of Document.
struct ChildDeclaration {
    Kind kind = Kind::structure;
    std::string name;
    std::vector<std::string> path;
    std::optional<std::uint64_t> id;
    Location location;
    std::vector<interface_index::Entry> interface_methods;
};

// Owns its data and remains valid after the source document and any
// interface indices are destroyed.
struct DeclarationDescription {
    Kind kind = Kind::structure;
    std::string name;
    std::vector<std::string> declaration_path;
    std::optional<std::uint64_t> declaration_id;
    Location location;
    std::vector<Field> fields;
    std::vector<Enumerator> enumerators;
    std::vector<AnnotationApplication> annotations;
    std::vector<std::string> generic_parameters;
    std::vector<ChildDeclaration> children;
    std::vector<interface_index::Entry> interface_methods;
};

// Queries a parsed schema document by exact full declaration path or explicit
// declaration ID, returning an owned description including direct nested
// children with kind, location, and interface methods where matched in
// interface_indices by exact dotted declaration path.
[[nodiscard]] std::expected<DeclarationDescription, LookupError> query_declaration(
    const Document& document,
    const DeclarationIdentity& declaration,
    std::span<const interface_index::Index> interface_indices = {});

} // namespace cx::model::capnp::schema
