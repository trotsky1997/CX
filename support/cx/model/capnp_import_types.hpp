// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_import_graph.hpp"

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace cx::model::capnp::schema {

enum class PrimitiveKind {
    none, void_, boolean, int8, int16, int32, int64, uint8, uint16, uint32,
    uint64, float32, float64, text, data
};

struct DeclarationPath {
    std::vector<std::size_t> indices;
};

// Indices and paths remain valid only while the graph is not structurally
// modified. No pointers into graph-owned declarations are retained.
struct ResolvedDeclaration {
    std::size_t node_index = 0;
    DeclarationPath path;
    Kind kind = Kind::structure;
    std::string qualified_name;
    std::string origin;
    Location location;
};

struct ImportedType {
    PrimitiveKind primitive = PrimitiveKind::none;
    std::string name;
    std::vector<ImportedType> arguments;
    std::optional<ResolvedDeclaration> declaration;
};

// Resolve a declared name relative to the owning node. Qualified names may
// begin with an import alias, for example Alias.Type.Nested.
std::expected<ResolvedDeclaration, Error> resolve_declaration(
    const ImportGraph& graph, std::size_t owning_node, std::string_view name,
    Location use_location = {});

// Resolve primitives and recursively resolve List(T). Structure and enum
// references carry a node index and declaration path, never an AST pointer.
std::expected<ImportedType, Error> resolve_type(
    const ImportGraph& graph, std::size_t owning_node, const Type& type,
    Location use_location = {});

const Declaration* declaration_at(const ImportGraph& graph,
                                  const ResolvedDeclaration& resolved) noexcept;

} // namespace cx::model::capnp::schema
