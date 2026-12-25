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
#include <string_view>
#include <vector>
#include <variant>

namespace cx::model::capnp::schema {

// Summary of a direct nested declaration owned independently of Document.
struct ChildDeclaration {
    Kind kind = Kind::structure;
    std::string name;
    std::vector<std::string> path;
    std::optional<std::uint64_t> id;
    Location location;
    std::vector<interface_index::Entry> interface_methods;
    // Source-level interface metadata, independent of a resolved method index.
    std::vector<std::string> interface_extends;
    std::vector<interface_model::Method> declared_interface_methods;
    std::vector<std::string> generic_parameters;
    std::vector<AnnotationApplication> annotations;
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
    // Source-level interface metadata, independent of a resolved method index.
    std::vector<std::string> interface_extends;
    std::vector<interface_model::Method> declared_interface_methods;
};

// Queries a parsed schema document by exact full declaration path or explicit
// declaration ID, returning an owned description including direct nested
// children with kind, location, and declared interface metadata. Resolved
// interface methods are also included where matched in
// interface_indices by exact dotted declaration path.
[[nodiscard]] std::expected<DeclarationDescription, LookupError> query_declaration(
    const Document& document,
    const DeclarationIdentity& declaration,
    std::span<const interface_index::Index> interface_indices = {});

// Local annotation declarations have a single source name and explicit ID.
// The returned value owns all targets, type arguments and source metadata.
using AnnotationIdentity = std::variant<std::uint64_t, std::string>;
[[nodiscard]] std::expected<AnnotationDeclaration, LookupError>
query_annotation_declaration(const Document& document, const AnnotationIdentity& identity);

struct AnnotationOccurrence {
    AnnotationTarget target;
    std::vector<std::string> declaration_path;
    std::optional<std::string> member_name;
    std::optional<std::uint16_t> member_ordinal;
    AnnotationApplication application;
};

// Find every application with this exact source name. Results own all fields,
// and preserve file-first, declaration/member/nested traversal order.
[[nodiscard]] std::vector<AnnotationOccurrence> query_annotation_applications(
    const Document& document, std::string_view name);

// Exact source alias lookup. This does not load or resolve the imported file.
[[nodiscard]] std::expected<Import, LookupError> query_import_declaration(
    const Document& document, std::string_view alias);

} // namespace cx::model::capnp::schema
