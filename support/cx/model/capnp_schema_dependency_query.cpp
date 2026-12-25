// SPDX-License-Identifier: Apache-2.0
#include "capnp_schema_dependency_query.hpp"

#include <algorithm>
#include <map>
#include <utility>

namespace cx::model::capnp::schema {
namespace {

using Key = std::pair<std::size_t, std::vector<std::size_t>>;

Key key_of(const ResolvedDeclaration& declaration) {
    return {declaration.node_index, declaration.path.indices};
}

std::expected<ResolvedDeclaration, Error> describe_path(
    const ImportGraph& graph, std::size_t node_index,
    const DeclarationPath& path) {
    if (node_index >= graph.nodes.size())
        return std::unexpected(Error{{}, "invalid schema node index"});
    if (path.indices.empty())
        return std::unexpected(Error{{}, "empty declaration path"});

    const auto& node = graph.nodes[node_index];
    const auto* children = &node.document.declarations;
    const Declaration* declaration = nullptr;
    std::string name;
    for (const auto index : path.indices) {
        if (index >= children->size())
            return std::unexpected(Error{{}, "invalid declaration path"});
        declaration = &(*children)[index];
        if (!name.empty()) name += '.';
        name += declaration->name;
        children = &declaration->nested;
    }
    return ResolvedDeclaration{node_index, path, declaration->kind,
                               std::move(name), node.identity, declaration->location};
}

std::expected<DeclarationPath, Error> find_path(
    const ImportGraph& graph, std::size_t node_index, std::string_view name) {
    if (node_index >= graph.nodes.size())
        return std::unexpected(Error{{}, "invalid schema node index"});
    if (name.empty())
        return std::unexpected(Error{{}, "empty declaration path"});

    DeclarationPath path;
    const auto* children = &graph.nodes[node_index].document.declarations;
    while (!name.empty()) {
        const auto dot = name.find('.');
        const auto part = name.substr(0, dot);
        if (part.empty())
            return std::unexpected(Error{{}, "invalid declaration path"});
        std::optional<std::size_t> found;
        for (std::size_t i = 0; i < children->size(); ++i) {
            if ((*children)[i].name != part) continue;
            if (found)
                return std::unexpected(Error{(*children)[i].location,
                                             "ambiguous declaration path"});
            found = i;
        }
        if (!found)
            return std::unexpected(Error{{}, "declaration not found"});
        path.indices.push_back(*found);
        children = &(*children)[*found].nested;
        if (dot == std::string_view::npos) break;
        name.remove_prefix(dot + 1);
        if (name.empty())
            return std::unexpected(Error{{}, "invalid declaration path"});
    }
    return path;
}

bool is_parameter(const ImportGraph& graph, const ResolvedDeclaration& owner,
                  std::string_view name) {
    if (name.find('.') != std::string_view::npos) return false;
    const auto* children = &graph.nodes[owner.node_index].document.declarations;
    for (const auto index : owner.path.indices) {
        if (index >= children->size()) return false;
        const auto& declaration = (*children)[index];
        if (std::find(declaration.generic_parameters.begin(),
                      declaration.generic_parameters.end(), name) !=
            declaration.generic_parameters.end()) return true;
        children = &declaration.nested;
    }
    return false;
}

std::expected<ResolvedDeclaration, Error> resolve_in_scope(
    const ImportGraph& graph, const ResolvedDeclaration& owner,
    std::string_view name, Location location) {
    auto scope = owner.path.indices;
    while (!scope.empty()) {
        auto parent = describe_path(graph, owner.node_index, DeclarationPath{scope});
        if (parent) {
            auto resolved = resolve_declaration(graph, owner.node_index,
                parent->qualified_name + "." + std::string(name), location);
            if (resolved) return resolved;
        }
        scope.pop_back();
    }
    return resolve_declaration(graph, owner.node_index, name, location);
}

void append_name(const ImportGraph& graph, const ResolvedDeclaration& owner,
                 const std::string& source_name, std::size_t source_index,
                 const std::string& name, Location location,
                 const std::vector<std::size_t>& arguments,
                 std::vector<DependencyReference>& output) {
    if (is_parameter(graph, owner, name)) {
        output.push_back({owner, source_name, source_index, arguments, name,
                          location, DependencyReferenceKind::generic_parameter,
                          std::nullopt, std::nullopt, false});
        return;
    }
    auto head = resolve_type(graph, owner.node_index, Type{name, {}}, location);
    if (head && head->primitive != PrimitiveKind::none) return;
    DependencyReference reference{owner, source_name, source_index, arguments,
        name, location, DependencyReferenceKind::unresolved,
        std::nullopt, std::nullopt, false};
    auto resolved = resolve_in_scope(graph, owner, name, location);
    if (resolved) {
        reference.kind = DependencyReferenceKind::declaration;
        reference.target = std::move(*resolved);
    } else {
        reference.error = resolved.error();
    }
    output.push_back(std::move(reference));
}

// Both schema types and interface method types have a name and type arguments.
// Keep argument positions for each occurrence, including unresolved arguments.
template<class TypeNode>
void append_references(const ImportGraph& graph, const ResolvedDeclaration& owner,
                       const std::string& source_name, std::size_t source_index,
                       Location location, const TypeNode& type,
                       std::vector<std::size_t>& arguments,
                       std::vector<DependencyReference>& output) {
    if (type.name != "List")
        append_name(graph, owner, source_name, source_index, type.name,
                    location, arguments, output);
    for (std::size_t i = 0; i < type.arguments.size(); ++i) {
        arguments.push_back(i);
        append_references(graph, owner, source_name, source_index, location,
                          type.arguments[i], arguments, output);
        arguments.pop_back();
    }
}

Location schema_location(const interface_model::Location& location) {
    return {location.offset, location.line, location.column};
}

void append_declaration_references(const ImportGraph& graph,
                                   const ResolvedDeclaration& owner,
                                   std::vector<DependencyReference>& output) {
    const auto* children = &graph.nodes[owner.node_index].document.declarations;
    const Declaration* declaration = nullptr;
    for (const auto index : owner.path.indices) {
        declaration = &(*children)[index];
        children = &declaration->nested;
    }
    if (!declaration) return;

    std::vector<std::size_t> arguments;
    for (std::size_t i = 0; i < declaration->fields.size(); ++i) {
        const auto& field = declaration->fields[i];
        append_references(graph, owner, field.name, i, field.location,
                          field.type, arguments, output);
    }
    if (declaration->kind != Kind::interface_type) return;

    // Extensions use the interface location and their position in the extends
    // list. Method references keep the method list index, ordinal, and the
    // parameter/result role plus member index independently.
    for (std::size_t i = 0; i < declaration->interface_extends.size(); ++i) {
        const auto begin = output.size();
        append_name(graph, owner, "extends", i, declaration->interface_extends[i],
                    declaration->location, arguments, output);
        for (std::size_t j = begin; j < output.size(); ++j)
            output[j].source_kind = DependencySourceKind::interface_base;
    }
    for (std::size_t i = 0; i < declaration->interface_methods.size(); ++i) {
        const auto& method = declaration->interface_methods[i];
        auto append_members = [&](const auto& members, DependencySourceKind role) {
            for (std::size_t member_index = 0; member_index < members.size(); ++member_index) {
                const auto& member = members[member_index];
                const auto begin = output.size();
                append_references(graph, owner, method.name + "." + member.name, i,
                                  schema_location(member.location), member.type, arguments, output);
                for (std::size_t j = begin; j < output.size(); ++j) {
                    output[j].source_kind = role;
                    output[j].method_ordinal = method.ordinal;
                    output[j].method_member_index = member_index;
                }
            }
        };
        append_members(method.parameters, DependencySourceKind::method_parameter);
        append_members(method.results, DependencySourceKind::method_result);
    }
}

} // namespace

std::expected<DeclarationDependencies, Error> query_declaration_dependencies(
    const ImportGraph& graph, std::size_t node_index,
    const DeclarationPath& declaration_path) {
    auto root = describe_path(graph, node_index, declaration_path);
    if (!root) return std::unexpected(root.error());

    DeclarationDependencies result;
    result.root = *root;
    result.declarations.push_back(*root);
    // A declaration is active until all its outgoing references have been
    // visited. Only edges to active declarations are cycles.
    std::map<Key, bool> active;
    active.emplace(key_of(*root), true);
    auto visit = [&](auto&& self, const ResolvedDeclaration& owner) -> void {
        const auto begin = result.references.size();
        append_declaration_references(graph, owner, result.references);
        const auto end = result.references.size();
        for (std::size_t i = begin; i < end; ++i) {
            if (!result.references[i].target) continue;
            // Copy before recursion, which can reallocate the references vector.
            const auto target = *result.references[i].target;
            const auto key = key_of(target);
            const auto found = active.find(key);
            if (found != active.end()) {
                result.references[i].cycle = found->second;
                continue;
            }
            active.emplace(key, true);
            result.declarations.push_back(target);
            self(self, target);
            active.find(key)->second = false;
        }
    };
    visit(visit, *root);
    active.find(key_of(*root))->second = false;
    return result;
}

std::expected<DeclarationDependencies, Error> query_declaration_dependencies(
    const ImportGraph& graph, std::size_t node_index,
    std::string_view declaration_path) {
    auto path = find_path(graph, node_index, declaration_path);
    if (!path) return std::unexpected(path.error());
    return query_declaration_dependencies(graph, node_index, *path);
}

} // namespace cx::model::capnp::schema
