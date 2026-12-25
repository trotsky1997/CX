// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_import_types.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cx::model::capnp::schema {

// All results own their strings and paths. Indices describe the supplied graph
// at query time and must be interpreted against that same graph structure.
enum class DependencyReferenceKind {
    declaration,
    unresolved,
    generic_parameter
};

enum class DependencySourceKind { field, interface_base, method_parameter, method_result };

struct DependencyReference {
    ResolvedDeclaration source;
    std::string field_name;
    std::size_t field_index = 0;
    // Empty for the field's outer type. Each index selects a type argument.
    std::vector<std::size_t> argument_path;
    std::string name;
    Location location;
    DependencyReferenceKind kind = DependencyReferenceKind::unresolved;
    std::optional<ResolvedDeclaration> target;
    std::optional<Error> error;
    // True for an edge to an active declaration during depth-first traversal.
    bool cycle = false;
    // Distinguish equally named input/output members; field_index retains
    // its original source-list index meaning for compatibility.
    DependencySourceKind source_kind = DependencySourceKind::field;
    std::optional<std::uint16_t> method_ordinal;
    std::optional<std::size_t> method_member_index;
};

struct DeclarationDependencies {
    ResolvedDeclaration root;
    // Root first, followed by reachable declarations in discovery order.
    std::vector<ResolvedDeclaration> declarations;
    // References are retained individually, including repeated and unresolved
    // references. Primitive types and List containers are not declarations.
    std::vector<DependencyReference> references;
};

// Query an exact dotted declaration path within one graph node. The path is
// local to that node and does not interpret its first component as an alias.
// Follow field and interface source type references transitively through the supplied import graph.
// Missing references remain in the result. An invalid root is an error.
[[nodiscard]] std::expected<DeclarationDependencies, Error>
query_declaration_dependencies(const ImportGraph& graph, std::size_t node_index,
                               std::string_view declaration_path);

// Query by structural declaration path, using the same indices as the import
// type resolver. An empty path does not identify a declaration.
[[nodiscard]] std::expected<DeclarationDependencies, Error>
query_declaration_dependencies(const ImportGraph& graph, std::size_t node_index,
                               const DeclarationPath& declaration_path);

} // namespace cx::model::capnp::schema
