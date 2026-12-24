// SPDX-License-Identifier: Apache-2.0
#include "capnp_import_types.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace cx::model::capnp::schema {
namespace {
std::vector<std::string_view> split(std::string_view name) {
    std::vector<std::string_view> parts;
    while (true) {
        const auto dot = name.find('.');
        parts.push_back(name.substr(0, dot));
        if (dot == std::string_view::npos) break;
        name.remove_prefix(dot + 1);
    }
    return parts;
}

const Declaration* descend(const std::vector<Declaration>& declarations,
                           std::string_view name, std::size_t& index) {
    for (std::size_t i = 0; i < declarations.size(); ++i) {
        if (declarations[i].name == name) { index = i; return &declarations[i]; }
    }
    return nullptr;
}

PrimitiveKind primitive(std::string_view n) {
    if (n == "Void") return PrimitiveKind::void_;
    if (n == "Bool") return PrimitiveKind::boolean;
    if (n == "Int8") return PrimitiveKind::int8;
    if (n == "Int16") return PrimitiveKind::int16;
    if (n == "Int32") return PrimitiveKind::int32;
    if (n == "Int64") return PrimitiveKind::int64;
    if (n == "UInt8") return PrimitiveKind::uint8;
    if (n == "UInt16") return PrimitiveKind::uint16;
    if (n == "UInt32") return PrimitiveKind::uint32;
    if (n == "UInt64") return PrimitiveKind::uint64;
    if (n == "Float32") return PrimitiveKind::float32;
    if (n == "Float64") return PrimitiveKind::float64;
    if (n == "Text") return PrimitiveKind::text;
    if (n == "Data") return PrimitiveKind::data;
    return PrimitiveKind::none;
}
}

std::expected<ResolvedDeclaration, Error> resolve_declaration(
    const ImportGraph& graph, std::size_t owner, std::string_view name, Location loc) {
    if (owner >= graph.nodes.size() || name.empty()) return std::unexpected(Error{loc, "invalid owning node or empty type name"});
    auto parts = split(name);
    std::size_t node = owner;
    std::size_t first = 0;
    if (parts.size() > 1) {
        auto aliases = graph.aliases.find(graph.nodes[owner].identity);
        if (aliases != graph.aliases.end()) {
            auto it = aliases->second.find(std::string(parts[0]));
            if (it != aliases->second.end()) { node = it->second; first = 1; }
        }
    }
    const auto& declarations = graph.nodes[node].document.declarations;
    std::size_t idx = 0;
    auto d = descend(declarations, parts[first], idx);
    if (!d) return std::unexpected(Error{loc, "unknown declaration: " + std::string(name)});
    DeclarationPath path{{idx}};
    for (std::size_t p = first + 1; p < parts.size(); ++p) {
        d = descend(d->nested, parts[p], idx);
        if (!d) return std::unexpected(Error{loc, "unknown nested declaration: " + std::string(name)});
        path.indices.push_back(idx);
    }
    ResolvedDeclaration out{node, std::move(path), d->kind, {}, graph.nodes[node].identity, d->location};
    for (std::size_t p = first; p < parts.size(); ++p) { if (!out.qualified_name.empty()) out.qualified_name += '.'; out.qualified_name += parts[p]; }
    return out;
}

std::expected<ImportedType, Error> resolve_type(const ImportGraph& graph, std::size_t owner,
                                                const Type& type, Location loc) {
    if (type.name == "List") {
        if (type.arguments.size() != 1) return std::unexpected(Error{loc, "List requires exactly one item type"});
        auto item = resolve_type(graph, owner, type.arguments.front(), loc);
        if (!item) return std::unexpected(item.error());
        return ImportedType{PrimitiveKind::none, "List", {std::move(*item)}, {}};
    }
    auto p = primitive(type.name);
    if (p != PrimitiveKind::none) {
        if (!type.arguments.empty()) return std::unexpected(Error{loc, "primitive type cannot have arguments"});
        return ImportedType{p, type.name, {}, {}};
    }
    auto d = resolve_declaration(graph, owner, type.name, loc);
    if (!d) return std::unexpected(d.error());
    return ImportedType{PrimitiveKind::none, type.name, {}, std::move(*d)};
}

const Declaration* declaration_at(const ImportGraph& graph, const ResolvedDeclaration& r) noexcept {
    if (r.node_index >= graph.nodes.size() || r.path.indices.empty()) return nullptr;
    const auto* list = &graph.nodes[r.node_index].document.declarations;
    const Declaration* d = nullptr;
    for (auto i : r.path.indices) {
        if (i >= list->size()) return nullptr;
        d = &(*list)[i]; list = &d->nested;
    }
    return d;
}
} // namespace cx::model::capnp::schema
