// SPDX-License-Identifier: Apache-2.0
#include "capnp_schema_declaration_query.hpp"

#include <string_view>
#include <utility>
#include <variant>

namespace cx::model::capnp::schema {
namespace {

struct Match {
    const Declaration* declaration;
    std::vector<std::string> path;
};

std::string join_path(std::span<const std::string> path) {
    std::string result;
    for (std::size_t i = 0; i < path.size(); ++i) {
        if (i > 0) result.push_back('.');
        result.append(path[i]);
    }
    return result;
}

void collect_matches(const std::vector<Declaration>& declarations,
                     const DeclarationIdentity& identity,
                     std::vector<std::string>& path,
                     std::vector<Match>& matches) {
    for (const auto& declaration : declarations) {
        path.push_back(declaration.name);
        bool matches_identity = false;
        if (const auto* id = std::get_if<std::uint64_t>(&identity)) {
            matches_identity = declaration.id && *declaration.id == *id;
        } else {
            matches_identity = path == std::get<std::vector<std::string>>(identity);
        }
        if (matches_identity) matches.push_back({&declaration, path});
        collect_matches(declaration.nested, identity, path, matches);
        path.pop_back();
    }
}

std::expected<std::vector<interface_index::Entry>, LookupError> find_interface_methods(
    std::span<const std::string> path,
    std::span<const interface_index::Index> interface_indices) {
    if (interface_indices.empty()) return std::vector<interface_index::Entry>{};

    const std::string qualified_name = join_path(path);
    const interface_index::Index* matched = nullptr;
    for (const auto& index : interface_indices) {
        if (index.root_name() != qualified_name) continue;
        if (matched) return std::unexpected(LookupError::ambiguous_declaration);
        matched = &index;
    }
    if (!matched) return std::vector<interface_index::Entry>{};

    const auto methods = matched->methods();
    return std::vector<interface_index::Entry>(methods.begin(), methods.end());
}

} // namespace

std::expected<DeclarationDescription, LookupError> query_declaration(
    const Document& document,
    const DeclarationIdentity& declaration,
    std::span<const interface_index::Index> interface_indices) {
    std::vector<Match> matches;
    std::vector<std::string> path;
    collect_matches(document.declarations, declaration, path, matches);
    if (matches.empty()) return std::unexpected(LookupError::unknown_declaration);
    if (matches.size() != 1) return std::unexpected(LookupError::ambiguous_declaration);

    const auto& match = matches.front();
    auto methods = find_interface_methods(match.path, interface_indices);
    if (!methods) return std::unexpected(methods.error());

    std::vector<ChildDeclaration> children;
    children.reserve(match.declaration->nested.size());
    for (const auto& nested : match.declaration->nested) {
        std::vector<std::string> child_path = match.path;
        child_path.push_back(nested.name);
        auto child_methods = find_interface_methods(child_path, interface_indices);
        if (!child_methods) return std::unexpected(child_methods.error());
        children.push_back(ChildDeclaration{
            .kind = nested.kind,
            .name = nested.name,
            .path = std::move(child_path),
            .id = nested.id,
            .location = nested.location,
            .interface_methods = std::move(*child_methods),
        });
    }

    return DeclarationDescription{
        .kind = match.declaration->kind,
        .name = match.declaration->name,
        .declaration_path = match.path,
        .declaration_id = match.declaration->id,
        .location = match.declaration->location,
        .fields = match.declaration->fields,
        .enumerators = match.declaration->enumerators,
        .annotations = match.declaration->annotations,
        .generic_parameters = match.declaration->generic_parameters,
        .children = std::move(children),
        .interface_methods = std::move(*methods),
    };
}

} // namespace cx::model::capnp::schema
